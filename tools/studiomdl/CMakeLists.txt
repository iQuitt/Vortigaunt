# studiomdl from the Half-Life 1 SDK, changed for Vortigaunt; under the SDK's own license (LICENSE here)
cmake_minimum_required(VERSION 3.16)
project(studiomdl C CXX)

add_executable(studiomdl
    utils/studiomdl/studiomdl.c
    utils/studiomdl/write.c
    utils/studiomdl/bmpread.c
    utils/studiomdl/tristrip.c
    utils/studiomdl/image.c
    utils/common/cmdlib.c
    utils/common/lbmlib.c
    utils/common/mathlib.c
    utils/common/scriplib.c
    utils/common/trilib.c
)
target_include_directories(studiomdl PRIVATE
    utils/common
    utils/studiomdl
    engine
    dlls
    public
    common
    stb
)
target_compile_definitions(studiomdl PRIVATE _CRT_SECURE_NO_WARNINGS _CRT_NONSTDC_NO_DEPRECATE WIN32 _WIN32)
if(MSVC)
    target_compile_options(studiomdl PRIVATE /W3)
endif()
set_target_properties(studiomdl PROPERTIES FOLDER "Tools")
install(TARGETS studiomdl RUNTIME DESTINATION .)
install(FILES LICENSE DESTINATION . RENAME studiomdl_LICENSE.txt)
