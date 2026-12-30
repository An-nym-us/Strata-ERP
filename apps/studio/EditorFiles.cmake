# studio_pack_editor(<target> <folder> <function>): builds the editor in <folder> with Vite and packs its files into the app
# <target>, which gives them as <function>() (whoever asks for them declares it: Side.h). It uses the Vue and Vite the client is built with, so nothing more is
# fetched. Without Node.js or the client's packages the app is built all the same, and its page says the editor is missing.
set(STUDIO_EDITOR_TOOLS "${CMAKE_CURRENT_LIST_DIR}/editor" CACHE INTERNAL "")

function(studio_pack_editor target folder function)
  set(client "${STRATA_SDK_INCLUDE}/../client")
  set(packed "${CMAKE_CURRENT_BINARY_DIR}/${function}.cpp")
  find_program(STUDIO_NODE node)
  if(STUDIO_NODE AND EXISTS "${client}/node_modules/vite/package.json")
    file(GLOB_RECURSE sources CONFIGURE_DEPENDS "${folder}/*.js" "${folder}/*.mjs" "${folder}/*.vue" "${folder}/*.css" "${folder}/*.html" "${folder}/*.svg" "${folder}/../static/*.svg" "${client}/src/*")
    add_custom_command(OUTPUT "${packed}"
      COMMAND "${STUDIO_NODE}" "${STUDIO_EDITOR_TOOLS}/pack.mjs" "${folder}" "${packed}" "${function}"
      DEPENDS ${sources} "${STUDIO_EDITOR_TOOLS}/pack.mjs"
      COMMENT "Building the editor of ${target}" VERBATIM)
  else()
    message(STATUS "${target}: no Node.js, or no packages in client/node_modules (npm ci there): built without its editor")
    file(CONFIGURE OUTPUT "${packed}" @ONLY CONTENT "// Written by the build (apps/studio/EditorFiles.cmake): there was no Node.js to build the editor with.\n#include <Strata/Sdk.h>\n#include <studio/Editor.h>\n\nStrata::TListView<const Studio::FPackedFile> @function@();\nStrata::TListView<const Studio::FPackedFile> @function@() noexcept(false)\n{\n\treturn {};\n}\n")
  endif()
  target_sources(${target} PRIVATE "${packed}")
endfunction()
