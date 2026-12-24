#include "DllWatcher.hpp"
#include "Constants.hpp"
#include "ProcessManager.hpp"

#include <winsock2.h>
#include <windows.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <deque>
#include <string>

using namespace std;

namespace DllWatcher
{

static FILE *out = 0;
static bool checkedEnabled = false;
static bool enabled = false;
static uint32_t lastWorldTimer = 0xFFFFFFFF;
static uint32_t framesSinceFlush = 0;
static uint8_t curRemote = 0, curRollback = 0;

// Confirmed frames only: a frame goes to the log file once it's older than any rollback can reach.
// Rollback rewinds CCCaster's frame counter; buffered frames at or after the rewind point are dropped
// and the re-simulated ones replace them. The live UDP stream is sent immediately (the overlay can
// tolerate a briefly wrong frame).
static const size_t CONFIRM_DEPTH = MAX_ROLLBACK + 1;
static std::deque<std::pair<uint64_t, std::string>> pending;

static void writeConfirmed ( size_t keep )
{
    while ( out && pending.size() > keep )
    {
        fwrite ( pending.front().second.data(), 1, pending.front().second.size(), out );
        pending.pop_front();
        if ( ++framesSinceFlush >= 60 )
        {
            fflush ( out );
            framesSinceFlush = 0;
        }
    }
}
static bool opponentConsent = false;

// Live stream: every frame line also goes out as one UDP datagram to 127.0.0.1:<port>
// (MYSTIC_STREAM_PORT, default 47243). UDP never blocks the game; with no listener it just drops.
static SOCKET streamSock = INVALID_SOCKET;
static sockaddr_in streamAddr;
static bool streamInit = false;

static void streamSend ( const char *data, int len )
{
    if ( !streamInit )
    {
        streamInit = true;
        WSADATA wsa;
        WSAStartup ( MAKEWORD ( 2, 2 ), &wsa );
        streamSock = socket ( AF_INET, SOCK_DGRAM, IPPROTO_UDP );
        if ( streamSock != INVALID_SOCKET )
        {
            u_long nonBlocking = 1;
            ioctlsocket ( streamSock, FIONBIO, &nonBlocking );
        }
        const char *env = getenv ( "MYSTIC_STREAM_PORT" );
        const int port = env ? atoi ( env ) : 47243;
        memset ( &streamAddr, 0, sizeof ( streamAddr ) );
        streamAddr.sin_family = AF_INET;
        streamAddr.sin_port = htons ( ( u_short ) port );
        streamAddr.sin_addr.s_addr = htonl ( INADDR_LOOPBACK );
    }
    if ( streamSock != INVALID_SOCKET )
        sendto ( streamSock, data, len, 0, ( const sockaddr * ) &streamAddr, sizeof ( streamAddr ) );
}

static bool isEnabled()
{
    if ( !checkedEnabled )
    {
        const string dir = ProcessManager::appDir + FOLDER "watch";
        const DWORD attr = GetFileAttributesA ( dir.c_str() );
        enabled = ( attr != INVALID_FILE_ATTRIBUTES ) && ( attr & FILE_ATTRIBUTE_DIRECTORY );
        checkedEnabled = true;
    }
    return enabled;
}

static void open()
{
    char name[64];
    const time_t now = time ( 0 );
    strftime ( name, sizeof ( name ), FOLDER "watch\\%Y%m%d-%H%M%S.jsonl", localtime ( &now ) );
    const string path = ProcessManager::appDir + name;
    out = fopen ( path.c_str(), "wb" );
    if ( !out )
        return;

    // Header line: schema and match setup, so a reader can parse the frames after it
    char line[512];
    const int n = snprintf ( line, sizeof ( line ), "{\"type\":\"header\",\"schema\":1,\"build\":\"" CC_VERSION "\","
              "\"p1\":{\"chara\":%u,\"moon\":%u,\"color\":%u},"
              "\"p2\":{\"chara\":%u,\"moon\":%u,\"color\":%u},\"stage\":%u,"
              "\"remote_player\":%u,\"opponent_inputs\":%s,\"rollback\":%u,\"confirmed_frames\":true}\n",
              *CC_P1_CHARACTER_ADDR, *CC_P1_MOON_SELECTOR_ADDR, *CC_P1_COLOR_SELECTOR_ADDR,
              *CC_P2_CHARACTER_ADDR, *CC_P2_MOON_SELECTOR_ADDR, *CC_P2_COLOR_SELECTOR_ADDR,
              *CC_STAGE_SELECTOR_ADDR,
              curRemote, ( curRemote && !opponentConsent ) ? "false" : "true", curRollback );
    fwrite ( line, 1, n, out );
    streamSend ( line, n );
}

static void player ( char *buf, size_t len, int idx, uint16_t input )
{
    const size_t off = idx * CC_PLR_STRUCT_SIZE;
#define P(ADDR, TYPE) ( * ( const TYPE * ) ( ( const char * ) ( ADDR ) + off ) )
    snprintf ( buf, len,
               "{\"seq\":%u,\"st\":%u,\"hp\":%u,\"red\":%u,\"guard\":%.1f,\"gq\":%.3f,\"meter\":%u,\"heat\":%u,"
               "\"x\":%d,\"y\":%d,\"vx\":%d,\"vy\":%d,\"face\":%u,\"noin\":%u,\"dir\":%u,\"btn\":%u}",
               P ( CC_P1_SEQUENCE_ADDR, uint32_t ), P ( CC_P1_SEQ_STATE_ADDR, uint32_t ),
               P ( CC_P1_HEALTH_ADDR, uint32_t ), P ( CC_P1_RED_HEALTH_ADDR, uint32_t ),
               P ( CC_P1_GUARD_BAR_ADDR, float ), P ( CC_P1_GUARD_QUALITY_ADDR, float ),
               P ( CC_P1_METER_ADDR, uint32_t ), P ( CC_P1_HEAT_ADDR, uint32_t ),
               P ( CC_P1_X_POSITION_ADDR, int32_t ), P ( CC_P1_Y_POSITION_ADDR, int32_t ),
               P ( CC_P1_X_VELOCITY_ADDR, int32_t ), P ( CC_P1_Y_VELOCITY_ADDR, int32_t ),
               P ( CC_P1_FACING_FLAG_ADDR, uint8_t ), P ( CC_P1_NO_INPUT_FLAG_ADDR, uint8_t ),
               input & 0xF, input >> 4 );
#undef P
}

void frame ( uint16_t p1Input, uint16_t p2Input, uint64_t netFrame, uint8_t remotePlayer, uint8_t rollback )
{
    curRemote = remotePlayer;
    curRollback = rollback;
    {
        // Default: keep everything. Kohl runs sets for data; the consent rule is enforced where
        // modeling happens (mystic-eyes only profiles people who said yes). MYSTIC_DROP_OPPONENT_INPUTS=1
        // drops a netplay opponent's inputs at the source anyway.
        const char *env = getenv ( "MYSTIC_DROP_OPPONENT_INPUTS" );
        opponentConsent = ! ( env && env[0] == '1' );
    }
    if ( remotePlayer && !opponentConsent )
    {
        if ( remotePlayer == 1 ) p1Input = 0;
        else p2Input = 0;
    }

    if ( !isEnabled() )
        return;

    if ( *CC_GAME_MODE_ADDR != CC_GAME_MODE_IN_GAME )
    {
        close();
        return;
    }

    const uint32_t worldTimer = *CC_WORLD_TIMER_ADDR;

    // Rollback: CCCaster's frame counter went back, so drop what we buffered from that frame on
    bool rewound = false;
    while ( !pending.empty() && pending.back().first >= netFrame )
    {
        pending.pop_back();
        rewound = true;
    }

    // Log each world-timer value once (frame steps repeat under pause), unless we just rewound
    if ( worldTimer == lastWorldTimer && !rewound )
        return;
    lastWorldTimer = worldTimer;

    if ( !out )
        open();
    if ( !out )
        return;

    char p1[512], p2[512];
    player ( p1, sizeof ( p1 ), 0, p1Input );
    player ( p2, sizeof ( p2 ), 1, p2Input );

    char line[1400];
    const int n = snprintf ( line, sizeof ( line ), "{\"t\":%u,\"intro\":%u,\"round\":%u,\"rt\":%u,\"real\":%u,\"tpause\":%u,"
              "\"cam\":[%d,%d],\"wins\":[%u,%u],\"p1\":%s,\"p2\":%s}\n",
              worldTimer, *CC_INTRO_STATE_ADDR, *CC_ROUND_COUNT_ADDR, *CC_ROUND_TIMER_ADDR,
              *CC_REAL_TIMER_ADDR, *CC_TRAINING_PAUSE_ADDR, *CC_CAMERA_X_ADDR, *CC_CAMERA_Y_ADDR,
              *CC_P1_WINS_ADDR, *CC_P2_WINS_ADDR, p1, p2 );
    if ( n > 0 && n < ( int ) sizeof ( line ) )
    {
        pending.emplace_back ( netFrame, std::string ( line, n ) );
        streamSend ( line, n );
    }

    writeConfirmed ( CONFIRM_DEPTH );
}

void close()
{
    writeConfirmed ( 0 );
    pending.clear();
    if ( out )
    {
        fclose ( out );
        out = 0;
    }
    lastWorldTimer = 0xFFFFFFFF;
    framesSinceFlush = 0;
}

} // namespace DllWatcher
