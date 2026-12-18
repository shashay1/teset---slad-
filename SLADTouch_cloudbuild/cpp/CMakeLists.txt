cmake_minimum_required(VERSION 3.21)

project(
	SLADTouch
	VERSION 0.2.3
	DESCRIPTION "SexLab Alpha Touching: a touch mode started from dialogue, with Fabulous Poser's posing built in"
	LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")

# CommonLibSSE-NG as a source dependency (AE only: runtime-independent through Address Library, so 1.6.1130 and 1.6.1170 both work)
set(BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(ENABLE_SKYRIM_SE OFF CACHE BOOL "" FORCE)
set(ENABLE_SKYRIM_AE ON CACHE BOOL "" FORCE)
set(ENABLE_SKYRIM_VR OFF CACHE BOOL "" FORCE)
set(COMMONLIB_ENABLE_IPO OFF CACHE BOOL "" FORCE)
add_subdirectory(${COMMONLIB_DIR} CommonLibSSE EXCLUDE_FROM_ALL)
include(${COMMONLIB_DIR}/cmake/CommonLibSSE.cmake)

add_commonlibsse_plugin(
	${PROJECT_NAME}
	NAME "SLADTouch"
	AUTHOR "TKL"
	SOURCES
		src/main.cpp
		src/Touch.cpp
		src/Sound.cpp
		src/poser/main.cpp)

target_include_directories(${PROJECT_NAME} PRIVATE src src/external src/poser)
target_precompile_headers(${PROJECT_NAME} PRIVATE src/poser/PCH.h)
target_compile_definitions(${PROJECT_NAME} PRIVATE NOMINMAX
	SP_NAME="SLADTouch" SP_AUTHOR="TKL"
	SP_VERSION="1.3.0" SP_VERSION_MAJOR=1 SP_VERSION_MINOR=3 SP_VERSION_PATCH=0)
target_compile_options(${PROJECT_NAME} PRIVATE /utf-8 /Zc:preprocessor /EHsc /W3 /bigobj
	/wd4005 /wd4061 /wd4068 /wd4200 /wd4201 /wd4265 /wd4266 /wd4371 /wd4514 /wd4582 /wd4583
	/wd4623 /wd4625 /wd4626 /wd4710 /wd4711 /wd4820 /wd4996 /wd5026 /wd5027 /wd5045 /wd5053
	/wd5204 /wd5220)
find_package(directxtk CONFIG REQUIRED)
target_link_libraries(${PROJECT_NAME} PRIVATE Microsoft::DirectXTK d3d11 d3dcompiler dxgi)
