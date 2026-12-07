cmake_minimum_required(VERSION 3.20)
project(sayit-weasel LANGUAGES CXX RC)

if(NOT WIN32)
  message(FATAL_ERROR "sayit-weasel TSF DLL can only be built on Windows.")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Static CRT so the TSF DLL has zero external VC++ runtime DLL dependencies in host apps.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

if(CMAKE_SIZEOF_VOID_P EQUAL 8)
  set(SAYIT_TSF_OUTPUT_NAME "sayit-tsf-x64")
else()
  set(SAYIT_TSF_OUTPUT_NAME "sayit-tsf-x86")
endif()

set(SAYIT_TSF_SOURCES
  WeaselTSF/CandidateList.cpp
  WeaselTSF/Compartment.cpp
  WeaselTSF/Composition.cpp
  WeaselTSF/DisplayAttribute.cpp
  WeaselTSF/DisplayAttributeInfo.cpp
  WeaselTSF/DisplayAttributeProvider.cpp
  WeaselTSF/dllmain.cpp
  WeaselTSF/EditSession.cpp
  WeaselTSF/EnumDisplayAttributeInfo.cpp
  WeaselTSF/Globals.cpp
  WeaselTSF/KeyEvent.cpp
  WeaselTSF/KeyEventSink.cpp
  WeaselTSF/LanguageBar.cpp
  WeaselTSF/Register.cpp
  WeaselTSF/Server.cpp
  WeaselTSF/stdafx.cpp
  WeaselTSF/TextEditSink.cpp
  WeaselTSF/ThreadMgrEventSink.cpp
  WeaselTSF/WeaselTSF.cpp
  WeaselTSF/WeaselTSF.def
  WeaselTSF/WeaselTSF.rc
  WeaselIPC/SayItClient.cpp
)

add_library(sayit_tsf SHARED ${SAYIT_TSF_SOURCES})

set_target_properties(sayit_tsf PROPERTIES
  OUTPUT_NAME "${SAYIT_TSF_OUTPUT_NAME}"
  PREFIX ""
)

target_include_directories(sayit_tsf PRIVATE
  "${CMAKE_CURRENT_SOURCE_DIR}/include"
  "${CMAKE_CURRENT_SOURCE_DIR}/WeaselTSF"
)

target_compile_definitions(sayit_tsf PRIVATE
  UNICODE
  _UNICODE
  WIN32_LEAN_AND_MEAN
  NOMINMAX
  WEASELTSF_EXPORTS
  VERSION_MAJOR=0
  VERSION_MINOR=1
  VERSION_PATCH=0
  PRODUCT_VERSION=0.1.0
  FILE_VERSION=\"0.1.0.0\"
)

if(MSVC)
  target_compile_options(sayit_tsf PRIVATE
    /W3
    /utf-8
    /EHsc
    /Zc:threadSafeInit-
  )
endif()

target_link_libraries(sayit_tsf PRIVATE
  user32
  gdi32
  advapi32
  shell32
  ole32
  oleaut32
  uuid
)
