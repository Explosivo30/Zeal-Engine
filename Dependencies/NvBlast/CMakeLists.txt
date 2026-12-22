# Static subset of Blast authoring. No PhysX simulation, toolkit or Unity wrapper.
file(GLOB blast_sources CONFIGURE_DEPENDS
    source/sdk/extensions/authoring/*.cpp
    source/sdk/extensions/authoringCommon/*.cpp
    source/sdk/globals/*.cpp)
add_library(zeal_blast STATIC ${blast_sources} source/sdk/common/NvBlastAssert.cpp)
target_include_directories(zeal_blast SYSTEM PUBLIC
    include include/shared/NvFoundation include/globals include/lowlevel
    include/extensions/authoring include/extensions/authoringCommon include/extensions/assetutils
    source/sdk/common source/sdk/extensions/authoring source/sdk/extensions/authoringCommon
    source/shared/NsFoundation/include)
target_compile_definitions(zeal_blast PRIVATE NOMINMAX _CRT_SECURE_NO_WARNINGS)
set_target_properties(zeal_blast PROPERTIES FOLDER Dependencies CXX_VISIBILITY_PRESET hidden)
if(MSVC)
    target_compile_options(zeal_blast PRIVATE /MP /bigobj /utf-8)
endif()
