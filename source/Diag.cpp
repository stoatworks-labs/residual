#include "Diag.h"

#include <cstdlib>
#include <ctime>
#include <fstream>
#include <mutex>

#if defined( _WIN32 )
	#include <windows.h>
#else
	#include <sys/stat.h>
#endif

namespace residual::diag
{
namespace
{
constexpr const char* kAppName = "residual";

std::mutex g_mutex;
std::string g_path;
bool g_wanted = false;///< init() has been called: log from the first line on
bool g_ready  = false;///< the folder is made and g_path names the file

std::string environmentVariable( const char* name )
{
	const char* value = std::getenv( name );
	return value ? std::string( value ) : std::string();
}

std::string homeDirectory()
{
#if defined( _WIN32 )
	std::string local = environmentVariable( "LOCALAPPDATA" );
	if( !local.empty() )
		return local;
	return environmentVariable( "USERPROFILE" );
#else
	return environmentVariable( "HOME" );
#endif
}

/// Same locations the rest of the fleet uses, so one folder holds everything.
std::string logDirectory()
{
	const std::string override_ = environmentVariable( "RESIDUAL_LOG_DIR" );
	if( !override_.empty() )
		return override_;

	const std::string home = homeDirectory();
#if defined( _WIN32 )
	return home + "\\" + kAppName + "\\logs";
#elif defined( __APPLE__ )
	return home + "/Library/Logs/" + kAppName;
#else
	const std::string state = environmentVariable( "XDG_STATE_HOME" );
	return ( state.empty() ? home + "/.local/state" : state ) + "/" + kAppName + "/logs";
#endif
}

void createDirectories( const std::string& path )
{
#if defined( _WIN32 )
	std::string partial;
	for( char c : path )
	{
		partial += c;
		if( c == '\\' || c == '/' )
			CreateDirectoryA( partial.c_str(), nullptr );
	}
	CreateDirectoryA( path.c_str(), nullptr );
#else
	//mkdir(2) on each prefix, never `mkdir -p` through a shell: the shell cost
	//milliseconds in a constructor a host times, and a quote anywhere in the
	//path ended its quoting, so no folder and no log (`rstest --construct`).
	for( size_t i = 1; i <= path.size(); ++i )
		if( i == path.size() || path[ i ] == '/' )
			::mkdir( path.substr( 0, i ).c_str(), 0755 );
#endif
}

std::string timestamp( const char* format )
{
	const std::time_t now = std::time( nullptr );
	std::tm local {};
#if defined( _WIN32 )
	localtime_s( &local, &now );
#else
	localtime_r( &now, &local );
#endif
	char buffer[ 64 ] {};
	std::strftime( buffer, sizeof( buffer ), format, &local );
	return buffer;
}

/// The folder, the file's name and the build line, on the first line logged.
/// Under g_mutex.
void openLog()
{
	const std::string directory = logDirectory();
	createDirectories( directory );
#if defined( _WIN32 )
	g_path = directory + "\\" + kAppName + "." + timestamp( "%Y-%m-%d" ) + ".log";
#else
	g_path = directory + "/" + kAppName + "." + timestamp( "%Y-%m-%d" ) + ".log";
#endif
	g_ready = true;

	std::ofstream file( g_path, std::ios::app );
	if( file )
		file << timestamp( "%Y-%m-%dT%H:%M:%S" ) << " INFO  " << kAppName << ": plugin loaded build=" << __DATE__
		     << " " << __TIME__ << std::endl;
}

void write( const char* level, const std::string& message )
{
	std::lock_guard<std::mutex> lock( g_mutex );
	if( !g_wanted )
		return;
	if( !g_ready )
		openLog();

	// Opened and closed per line rather than held open. An effect logs a
	// handful of lines per session, and a plugin holding a file handle open
	// for the life of the host is a worse trade than the open() cost. It also
	// means nothing is buffered when the host exits.
	std::ofstream file( g_path, std::ios::app );
	if( !file )
		return;
	file << timestamp( "%Y-%m-%dT%H:%M:%S" ) << " " << level << " " << kAppName << ": " << message
		 << std::endl;
}
} // namespace

void init()
{
	//No disk, no clock, no environment: the constructor calls this, and a
	//host instantiates a plugin against a deadline (Arena 7.29 deinitialises
	//one instance on another thread while it constructs the next, and deletes
	//the SDK's prototype mid-instantiateGL behind a slow constructor). The
	//folder, the file and the build line wait for the first line logged,
	//which is InitGL's.
	std::lock_guard<std::mutex> lock( g_mutex );
	g_wanted = true;
}

void info( const std::string& message )
{
	write( "INFO ", message );
}

void warn( const std::string& message )
{
	write( "WARN ", message );
}

void error( const std::string& message )
{
	write( "ERROR", message );
}

std::string logPath()
{
	std::lock_guard<std::mutex> lock( g_mutex );
	return g_path;
}

} // namespace residual::diag
