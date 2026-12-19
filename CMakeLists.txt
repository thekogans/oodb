cmake_minimum_required(VERSION 3.16...3.25)

# ==============================================================================
# 1. Versioning Details & Project Initialization
# ==============================================================================
set(THEKOGANS_OODB_MAJOR_VERSION 0)
set(THEKOGANS_OODB_MINOR_VERSION 1)
set(THEKOGANS_OODB_PATCH_VERSION 0)

# Generate Hex Version String dynamically: (MAJOR << 16) | (MINOR << 8) | PATCH
math(EXPR VERSION_HEX "(${THEKOGANS_OODB_MAJOR_VERSION} * 65536) + (${THEKOGANS_OODB_MINOR_VERSION} * 256) + ${THEKOGANS_OODB_PATCH_VERSION}")
string(HEX ${VERSION_HEX} HEX_STRING)
string(LENGTH "${HEX_STRING}" HEX_LEN)
while(HEX_LEN LESS 8)
    set(HEX_STRING "0${HEX_STRING}")
    string(LENGTH "${HEX_STRING}" HEX_LEN)
endwhile()
set(THEKOGANS_OODB_VERSION_HEX "0x${HEX_STRING}")

project(thekogans_oodb
    VERSION ${THEKOGANS_OODB_MAJOR_VERSION}.${THEKOGANS_OODB_MINOR_VERSION}.${THEKOGANS_OODB_PATCH_VERSION}
    LANGUAGES C CXX)

# ==============================================================================
# 2. Dependency Tracking
# ==============================================================================
# Locate your parent utilities layer. Inherits C++17 rules and include tracks automatically.
find_package(thekogans_util 0.39 REQUIRED)

# Platform-specific tracking dependencies
if(WIN32)
    set(PLATFORM_LIBS Ws2_32 Iphlpapi Advapi32)
elseif(APPLE)
    find_library(CORE_FOUNDATION_FRAMEWORK CoreFoundation REQUIRED)
    find_library(SYSTEM_CONFIGURATION_FRAMEWORK SystemConfiguration REQUIRED)
    set(PLATFORM_LIBS ${CORE_FOUNDATION_FRAMEWORK} ${SYSTEM_CONFIGURATION_FRAMEWORK})
endif()

# ==============================================================================
# 3. Main Target Construction & Processor Definitions
# ==============================================================================
option(BUILD_SHARED_LIBS "Build shared libraries instead of static" ON)
add_library(thekogans_oodb)

# Define version macros matching your configuration matrix
target_compile_definitions(thekogans_oodb PUBLIC
    THEKOGANS_OODB_MAJOR_VERSION=${THEKOGANS_OODB_MAJOR_VERSION}
    THEKOGANS_OODB_MINOR_VERSION=${THEKOGANS_OODB_MINOR_VERSION}
    THEKOGANS_OODB_PATCH_VERSION=${THEKOGANS_OODB_PATCH_VERSION}
    THEKOGANS_OODB_VERSION=${THEKOGANS_OODB_VERSION_HEX})

# Automated Configuration Context Definitions via Generator Expressions
target_compile_definitions(thekogans_oodb PUBLIC
    THEKOGANS_OODB_CONFIG_$<CONFIG>)

target_compile_definitions(thekogans_oodb PUBLIC
    $<$<BOOL:${BUILD_SHARED_LIBS}>:THEKOGANS_OODB_TYPE_Shared>
    $<$<NOT:$<BOOL:${BUILD_SHARED_LIBS}>>:THEKOGANS_OODB_TYPE_Static>)

if(WIN32)
    target_compile_definitions(thekogans_oodb PRIVATE
        _CRT_SECURE_NO_WARNINGS
        _LIB_THEKOGANS_OODB_BUILD)
endif()

# Bind headers path
target_include_directories(thekogans_oodb
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src)

# Core Source Units
target_sources(thekogans_oodb PRIVATE
    src/Block.cpp
    src/BTree.cpp
    src/BTreeAllocator.cpp
    src/BTreeAllocatorBTree.cpp
    src/BTreeKeys.cpp
    src/BTreeRegistry.cpp
    src/Config.cpp
    src/File.cpp
    src/Header.cpp
    src/HeapWalker.cpp
    src/Object.cpp
    src/Objects.cpp
    src/Range.cpp
    src/SerializableValues.cpp
    src/SlabObjectDepot.cpp
    src/Transaction.cpp
    src/TypeDictionary.cpp)

# Conditional platform sources (e.g., Windows NamedPipes)
if(WIN32)
    target_sources(thekogans_oodb PRIVATE src/NamedPipe.cpp)
endif()

# ==============================================================================
# 4. Target Linkage Binding
# ==============================================================================
target_link_libraries(thekogans_oodb
    PUBLIC
        thekogans::thekogans_util
        ${PLATFORM_LIBS})

# ==============================================================================
# 5. Compiler Suppressions (Synchronized with util options)
# ==============================================================================
set(GCC_NO_WARN "-Wno-unused-parameter" "-Wno-interference-size")
set(MSVC_NO_WARN "/wd4100" "/wd4018")

target_compile_options(thekogans_oodb PRIVATE
    "$<$<CXX_COMPILER_ID:GNU>:${GCC_NO_WARN}>"
    "$<$<CXX_COMPILER_ID:MSVC>:${MSVC_NO_WARN}>")

# ==============================================================================
# 6. Installation and Export Architecture
# ==============================================================================
include(CMakePackageConfigHelpers)
include(GNUInstallDirs)

set(OODB_CMAKE_INSTALL_DIR "${CMAKE_INSTALL_LIBDIR}/cmake/thekogans_oodb")

install(TARGETS thekogans_oodb
    EXPORT thekogans_oodb_targets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

install(EXPORT thekogans_oodb_targets
    FILE thekogans_oodbTargets.cmake
    NAMESPACE thekogans::
    DESTINATION ${OODB_CMAKE_INSTALL_DIR})

# Install public headers safely retaining organization boundaries
install(DIRECTORY include/
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
    FILES_MATCHING PATTERN "*.h" PATTERN "*.hpp")

write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/thekogans_oodbConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion)

configure_package_config_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/thekogans_oodbConfig.cmake.in"
    "${CMAKE_CURRENT_BINARY_DIR}/thekogans_oodbConfig.cmake"
    INSTALL_DESTINATION ${OODB_CMAKE_INSTALL_DIR})

install(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/thekogans_oodbConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/thekogans_oodbConfigVersion.cmake"
    DESTINATION ${OODB_CMAKE_INSTALL_DIR})

# ==============================================================================
# 7. Automated Pkg-Config Generation (.pc File)
# ==============================================================================
set(PC_LIBS_PRIVATE "")
foreach(LIB_ITEM IN LISTS PLATFORM_LIBS)
    set(PC_LIBS_PRIVATE "${PC_LIBS_PRIVATE} -l${LIB_ITEM}")
endforeach()

configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/thekogans_oodb.pc.in"
    "${CMAKE_CURRENT_BINARY_DIR}/thekogans_oodb.pc"
    @ONLY)

install(FILES "${CMAKE_CURRENT_BINARY_DIR}/thekogans_oodb.pc"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/pkgconfig)
