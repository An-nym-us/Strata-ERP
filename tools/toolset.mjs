// Says which of the newest Visual Studio's toolsets everything is built with (tools/studio.ps1, .github/workflows/ci.yml): the newest whose
// compiler makes right programs (cmake/CompilerTrust.cpp, 996), or the one STRATA_TOOLSET names.
import { toolset } from './lib.mjs'

if (!toolset()) {
  console.error('no toolset of the newest Visual Studio makes right programs: add another in the Visual Studio Installer (MSVC v14.50 or v14.44)')
  process.exitCode = 1
}
console.log(toolset())
