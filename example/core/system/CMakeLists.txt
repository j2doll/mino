cmake_minimum_required(VERSION 3.24)

project(core_system_example_project VERSION 0.1 LANGUAGES CXX)
set(EXE_NAME "core_system_example") 

if(NOT DEFINED CMAKE_CXX_STANDARD)
    set(CMAKE_CXX_STANDARD 17)
endif() 
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT DEFINED MINO_DIR)
   set(MINO_DIR "${CMAKE_SOURCE_DIR}/mino")
endif()
# set(MINO_DIR "C:/opt/mino")
 
file(GLOB SRC_FILES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/test_*.cpp")
add_executable(${EXE_NAME} ${SRC_FILES} main.cpp)

if(EXISTS "${CMAKE_SOURCE_DIR}/mino/cmake-module")
    file(GLOB MINO_CMAKE_FILES "${CMAKE_SOURCE_DIR}/mino/cmake-module/Use*.cmake")
    foreach(FILE ${MINO_CMAKE_FILES})
        include(${FILE})
    endforeach()    
else()
    if(EXISTS "${MINO_DIR}/lib/cmake/mino")
        file(GLOB MINO_CMAKE_FILES "${MINO_DIR}/lib/cmake/mino/Use*.cmake")
        foreach(FILE ${MINO_CMAKE_FILES})
            include(${FILE})
        endforeach()    
    else()
        message(FATAL_ERROR "Please check MINO_DIR path.")
    endif()
endif() 
use_mino_core(${EXE_NAME} "${MINO_DIR}")

# example that tests crash handling
add_executable(core_crash crash.cpp)
use_mino_core(core_crash "${MINO_DIR}")
if(WIN32)
    target_link_libraries(core_crash PRIVATE dbghelp)
    if(MSVC)
        target_compile_options(core_crash PRIVATE $<$<CONFIG:Debug,RelWithDebInfo>:/Zi>)
        target_link_options(core_crash PRIVATE $<$<CONFIG:Debug,RelWithDebInfo>:/DEBUG>)
    endif()
elseif(UNIX AND NOT APPLE)
    target_compile_options(core_crash PRIVATE $<$<CONFIG:Debug,RelWithDebInfo>:-g>)
endif()



