
# assimp (includes zlibstatic)
if(ASSIMP_STATIC_LIB)
    set(BUILD_SHARED_LIBS OFF)
else()
    set(BUILD_SHARED_LIBS ON)
endif()
add_subdirectory(assimp)
set_property(TARGET assimp PROPERTY FOLDER "ThirdParty")

# Assimp include wrapper (assimp manages its own includes via generator expressions,
# so we use an INTERFACE library to expose the source include path to consumers)
add_library(assimp_includes INTERFACE)
target_include_directories(assimp_includes INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/assimp/include)
target_link_libraries(assimp_includes INTERFACE assimp)

# rapidjson, header only, for the glTF
add_library(rapidjson_headers INTERFACE)
target_include_directories(rapidjson_headers INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/assimp/contrib/rapidjson/include)

# zlib headers (from assimp's internal build) as an INTERFACE target
add_library(zlib_headers INTERFACE)
target_include_directories(zlib_headers INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/assimp/contrib/zlib
    ${CMAKE_CURRENT_BINARY_DIR}/assimp/contrib/zlib
)


# Lithtech SDK (Windows only - MSVC)
if(WIN32)
    set(ENABLE_LITHTECH ON)
    add_subdirectory(lithtech)
else()
    set(ENABLE_LITHTECH OFF)
    message(STATUS "Lithtech SDK disabled on Linux")
endif()
set(ENABLE_LITHTECH ${ENABLE_LITHTECH} PARENT_SCOPE)

#Discord Social SDK (prebuilt)
add_library(discord_partner_sdk SHARED IMPORTED GLOBAL)
if(WIN32)
    set_target_properties(discord_partner_sdk PROPERTIES
        IMPORTED_IMPLIB "${CMAKE_CURRENT_SOURCE_DIR}/discord_social_sdk/lib/release/discord_partner_sdk.lib"
        IMPORTED_LOCATION "${CMAKE_CURRENT_SOURCE_DIR}/discord_social_sdk/bin/release/discord_partner_sdk.dll"
    )
else()
    set_target_properties(discord_partner_sdk PROPERTIES
        IMPORTED_LOCATION "${CMAKE_CURRENT_SOURCE_DIR}/discord_social_sdk/lib/release/libdiscord_partner_sdk.so"
        IMPORTED_NO_SONAME TRUE
    )
endif()
target_include_directories(discord_partner_sdk INTERFACE
    "${CMAKE_CURRENT_SOURCE_DIR}/discord_social_sdk/include"
)

# lzma
add_subdirectory(lzma)

# VTFLib (Valve Texture Format - from VTFEdit-Reloaded, LGPL 2.1+)
# Patched for static/cross-platform build; DXT compression (Compressonator) removed.
set(VTFLIB_DIR "${CMAKE_CURRENT_SOURCE_DIR}/VTFLib")
add_library(vtflib STATIC
    ${VTFLIB_DIR}/Error.cpp
    ${VTFLIB_DIR}/FileReader.cpp
    ${VTFLIB_DIR}/FileWriter.cpp
    ${VTFLIB_DIR}/Float16.cpp
    ${VTFLIB_DIR}/MemoryReader.cpp
    ${VTFLIB_DIR}/MemoryWriter.cpp
    ${VTFLIB_DIR}/Proc.cpp
    ${VTFLIB_DIR}/ProcReader.cpp
    ${VTFLIB_DIR}/ProcWriter.cpp
    ${VTFLIB_DIR}/VMTFile.cpp
    ${VTFLIB_DIR}/VMTGroupNode.cpp
    ${VTFLIB_DIR}/VMTIntegerNode.cpp
    ${VTFLIB_DIR}/VMTNode.cpp
    ${VTFLIB_DIR}/VMTSingleNode.cpp
    ${VTFLIB_DIR}/VMTStringNode.cpp
    ${VTFLIB_DIR}/VMTValueNode.cpp
    ${VTFLIB_DIR}/VMTWrapper.cpp
    ${VTFLIB_DIR}/VTFFile.cpp
    ${VTFLIB_DIR}/VTFLib.cpp
    ${VTFLIB_DIR}/VTFMathlib.cpp
    ${VTFLIB_DIR}/VTFWrapper.cpp
)
target_include_directories(vtflib PUBLIC ${VTFLIB_DIR})
target_compile_definitions(vtflib PUBLIC VTFLIB_STATIC)
set_target_properties(vtflib PROPERTIES
    CXX_STANDARD 17
    POSITION_INDEPENDENT_CODE ON
    FOLDER "ThirdParty"
)
if(MSVC)
    target_compile_definitions(vtflib PRIVATE _CRT_SECURE_NO_WARNINGS _CRT_NONSTDC_NO_DEPRECATE)
endif()

# bzip2 1.0.8, for the file list of Nexon archives
add_library(bz2 STATIC
    bzip2/blocksort.c
    bzip2/huffman.c
    bzip2/crctable.c
    bzip2/randtable.c
    bzip2/compress.c
    bzip2/decompress.c
    bzip2/bzlib.c
)
target_include_directories(bz2 PUBLIC bzip2)
if(MSVC)
    target_compile_options(bz2 PRIVATE /wd4244 /wd4267 /wd4996)
endif()
set_property(TARGET bz2 PROPERTY FOLDER "ThirdParty")

# lz4
add_library(lz4 STATIC
    lz4/lib/lz4.c
    lz4/lib/lz4hc.c
    lz4/lib/lz4frame.c
    lz4/lib/xxhash.c
)
target_include_directories(lz4 PUBLIC lz4/lib)
set_property(TARGET lz4 PROPERTY FOLDER "ThirdParty")

# the Granny2 SDK belongs to the GR2 plugin: plugins/gr2

# gcl (header-only)
add_library(gcl_headers INTERFACE)
target_include_directories(gcl_headers INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/gcl")

# audio (header-only: dr_mp3, dr_wav, stb_vorbis) 
add_library(audio_headers INTERFACE)
target_include_directories(audio_headers INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/audio")

# libimagequant (color quantization - used by sprite conversion)
set(LIQ_DIR "${CMAKE_CURRENT_SOURCE_DIR}/libimagequant")
add_library(libimagequant STATIC
    ${LIQ_DIR}/libimagequant.c
    ${LIQ_DIR}/blur.c
    ${LIQ_DIR}/kmeans.c
    ${LIQ_DIR}/mediancut.c
    ${LIQ_DIR}/mempool.c
    ${LIQ_DIR}/nearest.c
    ${LIQ_DIR}/pam.c
    ${LIQ_DIR}/remap.c
)
target_include_directories(libimagequant PUBLIC ${LIQ_DIR})
set_target_properties(libimagequant PROPERTIES
    C_STANDARD 99
    POSITION_INDEPENDENT_CODE ON
    FOLDER "ThirdParty"
)

# ankerl::unordered_dense (via FetchContent)
include(FetchContent)
FetchContent_Declare(
    unordered_dense
    GIT_REPOSITORY https://github.com/martinus/unordered_dense.git
    GIT_TAG        v4.4.0
)
FetchContent_MakeAvailable(unordered_dense)
# librw (RenderWare DFF/TXD reader, MIT), headless
file(GLOB_RECURSE LIBRW_SOURCES CONFIGURE_DEPENDS
    ${CMAKE_CURRENT_SOURCE_DIR}/librw/src/*.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/librw/src/gl/glad/glad.c
)
# PS2 only, not in librw's own list
list(FILTER LIBRW_SOURCES EXCLUDE REGEX "ps2/(ps2file|ps2immed|ps2render)\.cpp$")
add_library(librw STATIC ${LIBRW_SOURCES})
target_include_directories(librw PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/librw)
target_compile_definitions(librw PUBLIC RW_NULL PRIVATE LODEPNG_NO_COMPILE_CPP)
set_target_properties(librw PROPERTIES
    CXX_STANDARD 17
    POSITION_INDEPENDENT_CODE ON
    FOLDER "ThirdParty"
)
if(MSVC)
    target_compile_options(librw PRIVATE /wd4996 /wd4244 /wd4267 /wd4305 /W0)
    target_compile_definitions(librw PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()
