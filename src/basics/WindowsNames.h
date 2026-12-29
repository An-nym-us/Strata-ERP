// Windows' own names, in place of <Windows.h>: the headers below hold them, and stand here one by one because no file that uses
// a name of Windows is to know which of them it is in. A file that talks to the network includes <WinSock2.h> before this one.
#pragma once

#ifdef _WIN32
#	ifndef NOMINMAX
#		define NOMINMAX
#	endif
#	include <Windows.h> // IWYU pragma: export

// After the one above, without which none of these can stand.
#	include <WinBase.h>           // IWYU pragma: export
#	include <WinNls.h>            // IWYU pragma: export
#	include <basetsd.h>           // IWYU pragma: export
#	include <consoleapi.h>        // IWYU pragma: export
#	include <errhandlingapi.h>    // IWYU pragma: export
#	include <excpt.h>             // IWYU pragma: export
#	include <fileapi.h>           // IWYU pragma: export
#	include <handleapi.h>         // IWYU pragma: export
#	include <heapapi.h>           // IWYU pragma: export
#	include <ioapiset.h>          // IWYU pragma: export
#	include <jobapi2.h>           // IWYU pragma: export
#	include <libloaderapi.h>      // IWYU pragma: export
#	include <memoryapi.h>         // IWYU pragma: export
#	include <minwinbase.h>        // IWYU pragma: export
#	include <minwindef.h>         // IWYU pragma: export
#	include <namedpipeapi.h>      // IWYU pragma: export
#	include <processenv.h>        // IWYU pragma: export
#	include <processthreadsapi.h> // IWYU pragma: export
#	include <securitybaseapi.h>   // IWYU pragma: export
#	include <stringapiset.h>      // IWYU pragma: export
#	include <synchapi.h>          // IWYU pragma: export
#	include <sysinfoapi.h>        // IWYU pragma: export
#	include <winerror.h>          // IWYU pragma: export
#	include <winnt.h>             // IWYU pragma: export
#endif
