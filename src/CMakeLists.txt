# Keep the YAML dependency local to the split codec.
include(FetchContent)
function(studio_add_yaml)
    set(CMAKE_POLICY_VERSION_MINIMUM 3.10)
    set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
    set(CMAKE_AUTOMOC OFF)
    if(POLICY CMP0135)
        cmake_policy(SET CMP0135 NEW)
    endif()
    set(YAML_CPP_BUILD_TESTS OFF)
    set(YAML_CPP_BUILD_TOOLS OFF)
    set(YAML_CPP_BUILD_CONTRIB OFF)
    set(YAML_CPP_INSTALL OFF)
    set(YAML_BUILD_SHARED_LIBS OFF)
    FetchContent_Declare(yaml-cpp
        URL https://codeload.github.com/jbeder/yaml-cpp/tar.gz/refs/tags/0.8.0
        URL_HASH SHA256=fbe74bbdcee21d656715688706da3c8becfd946d92cd44705cc6098bb23b3a16)
    FetchContent_MakeAvailable(yaml-cpp)
endfunction()
studio_add_yaml()

file(GLOB_RECURSE STUDIO_INTERNAL_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/*.h")
list(REMOVE_ITEM STUDIO_INTERNAL_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/app/main.cpp")

set(SPLIT_CODEC "${CMAKE_CURRENT_SOURCE_DIR}/modules/task/integration/exchange/split_codec.cpp")
list(REMOVE_ITEM STUDIO_INTERNAL_SOURCES "${SPLIT_CODEC}")
add_library(StudioSplitCodec STATIC "${SPLIT_CODEC}")
target_link_libraries(StudioSplitCodec PRIVATE Qt5::Core yaml-cpp::yaml-cpp)
target_compile_definitions(StudioSplitCodec PRIVATE QT_NO_KEYWORDS NOMINMAX)

add_library(DeepLearningStudioLib STATIC ${STUDIO_INTERNAL_SOURCES} common/ui/studio_theme.qrc)
target_include_directories(DeepLearningStudioLib PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
set(studio_core DeepLearning::Core)
if(TARGET DeepLearning::Integration)
    set(studio_core "$<IF:$<CONFIG:Integration>,DeepLearning::Integration,DeepLearning::Core>")
endif()
target_link_libraries(DeepLearningStudioLib PUBLIC
    ${studio_core}
    Qt5::Widgets
    Qt5::Concurrent
    Qt5::Svg
    PRIVATE StudioSplitCodec)
target_compile_definitions(DeepLearningStudioLib PUBLIC QT_NO_KEYWORDS NOMINMAX)

if(DeepLearning_TENSORRT_RUNTIME_DLLS)
    set_property(SOURCE modules/model_management/application/weight_conversion.cpp
                        modules/execution/application/execution_module.cpp
                 APPEND PROPERTY COMPILE_DEFINITIONS STUDIO_HAS_TENSORRT)
endif()

add_executable(DeepLearningStudio WIN32
    "${CMAKE_SOURCE_DIR}/resources/studio.qrc"
    app/main.cpp)
if(WIN32)
    target_sources(DeepLearningStudio PRIVATE "${CMAKE_SOURCE_DIR}/resources/studio.rc")
endif()
target_link_libraries(DeepLearningStudio PRIVATE DeepLearningStudioLib)
set_target_properties(DeepLearningStudio PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/$<CONFIG>")
if(TARGET DeepLearning::Integration)
    set_target_properties(DeepLearningStudio PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY_INTEGRATION "$<TARGET_FILE_DIR:DeepLearning::Integration>"
        PDB_OUTPUT_DIRECTORY_INTEGRATION "$<TARGET_FILE_DIR:DeepLearning::Integration>")
endif()

qt5_add_translation(STUDIO_TRANSLATIONS
    "${CMAKE_SOURCE_DIR}/resources/translations/studio_zh_CN.ts")
add_custom_target(studio_translations DEPENDS ${STUDIO_TRANSLATIONS})
get_filename_component(STUDIO_QT_TRANSLATIONS_DIR "${Qt5_DIR}/../../../translations" ABSOLUTE)
set(STUDIO_QT_TRANSLATION_ENTRY "")
if(EXISTS "${STUDIO_QT_TRANSLATIONS_DIR}/qt_zh_CN.qm")
    set(STUDIO_QT_TRANSLATION_ENTRY
        "<file alias=\"qt_zh_CN.qm\">${STUDIO_QT_TRANSLATIONS_DIR}/qt_zh_CN.qm</file>")
endif()
set(STUDIO_TRANSLATIONS_QRC "${CMAKE_CURRENT_BINARY_DIR}/studio_translations.qrc")
configure_file("${CMAKE_SOURCE_DIR}/resources/translations/translations.qrc.in"
    "${STUDIO_TRANSLATIONS_QRC}" @ONLY)
target_sources(DeepLearningStudio PRIVATE "${STUDIO_TRANSLATIONS_QRC}")
add_dependencies(DeepLearningStudio studio_translations)
# The shell UI test embeds the same generated translations resource.
set(STUDIO_TRANSLATIONS_QRC "${STUDIO_TRANSLATIONS_QRC}" PARENT_SCOPE)

# The solution belongs to the root directory's project() call.
set_property(DIRECTORY "${CMAKE_SOURCE_DIR}" PROPERTY VS_STARTUP_PROJECT DeepLearningStudio)
if(MSVC)
    set_property(TARGET DeepLearningStudio PROPERTY VS_DEBUGGER_ENVIRONMENT
        "PATH=${VTK_RUNTIME_DIR};${TBB_RUNTIME_DIR};${LIBUV_RUNTIME_DIR};${LIBTORCH_RUNTIME_DIR};%PATH%")
    set_property(TARGET DeepLearningStudio PROPERTY VS_DEBUGGER_WORKING_DIRECTORY
        "$<$<CONFIG:Integration>:$<TARGET_FILE_DIR:DeepLearningStudio>>")
endif()
studio_copy_runtime(DeepLearningStudio)

# Refresh optional training resources even when the executable is up to date.
add_custom_target(studio_pretrained_models
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_SOURCE_DIR}/pretrained_model"
        "$<TARGET_FILE_DIR:DeepLearningStudio>/pretrained_model"
    VERBATIM)
add_dependencies(DeepLearningStudio studio_pretrained_models)
