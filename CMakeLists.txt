cmake_minimum_required(VERSION 3.20)

project(TaskNotes
    VERSION 1.6.1
    DESCRIPTION "Native Windows 11 Desktop Tasks & Notes Widget"
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Core library shared by TaskNotes.exe and unit tests
add_library(tasknotes_core STATIC
    src/app/AppController.cpp
    src/config/ConfigManager.cpp
    src/notes/MarkdownParser.cpp
    src/notes/NotesStore.cpp
    src/schedule/DailyScheduler.cpp
    src/todo/TodoStore.cpp
    src/ui/DesktopNotesWidget.cpp
    src/ui/DailyScheduleView.cpp
    src/ui/NotesEditorControl.cpp
    src/ui/NotesWorkspaceView.cpp
    src/ui/ScratchpadView.cpp
    src/ui/DashboardWindow.cpp
    src/ui/ScrollHelper.cpp
)

target_include_directories(tasknotes_core
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
        ${CMAKE_CURRENT_SOURCE_DIR}/resources
)

target_compile_definitions(tasknotes_core
    PUBLIC
        UNICODE
        _UNICODE
        WIN32_LEAN_AND_MEAN
        NOMINMAX
)

# Zero runtime dependencies: native Windows UI & storage libraries only
target_link_libraries(tasknotes_core
    PUBLIC
        dwmapi
        user32
        gdi32
        advapi32
        shell32
)

if(MSVC)
    target_compile_options(tasknotes_core PRIVATE /W4 /EHsc /permissive-)
    set_property(TARGET tasknotes_core PROPERTY
        MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>"
    )
elseif(MINGW)
    target_compile_options(tasknotes_core PRIVATE -Wall -Wextra -Wpedantic)
endif()

# Main Win32 GUI executable
add_executable(TaskNotes WIN32
    src/main.cpp
    resources/TaskNotes.rc
)

target_link_libraries(TaskNotes PRIVATE tasknotes_core)

if(MSVC)
    target_compile_options(TaskNotes PRIVATE /W4 /EHsc /permissive-)
    set_property(TARGET TaskNotes PROPERTY
        MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>"
    )
    target_link_options(TaskNotes PRIVATE /SUBSYSTEM:WINDOWS /MANIFEST:NO)
elseif(MINGW)
    target_compile_options(TaskNotes PRIVATE -Wall -Wextra -Wpedantic)
    target_link_options(TaskNotes PRIVATE -municode -mwindows -static-libgcc -static-libstdc++)
endif()

# Zero-dependency unit tests
include(CTest)
if(BUILD_TESTING)
    add_executable(tasknotes_tests
        tests/test_main.cpp
        tests/test_todo.cpp
        tests/test_daily_scheduler.cpp
        tests/test_daily_view.cpp
        tests/test_markdown.cpp
        tests/test_notes_store.cpp
        tests/test_notes_view.cpp
        tests/test_scratchpad_view.cpp
        tests/test_scroll.cpp
        tests/test_config.cpp
        tests/test_desktop_notes.cpp
        tests/test_dashboard.cpp
        tests/test_app.cpp
    )
    target_link_libraries(tasknotes_tests PRIVATE tasknotes_core)

    if(MSVC)
        target_compile_options(tasknotes_tests PRIVATE /W4 /EHsc /permissive-)
        set_property(TARGET tasknotes_tests PROPERTY
            MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>"
        )
    elseif(MINGW)
        target_compile_options(tasknotes_tests PRIVATE -Wall -Wextra -Wpedantic)
        target_link_options(tasknotes_tests PRIVATE -static-libgcc -static-libstdc++)
    endif()

    add_test(NAME TaskNotesUnitTests COMMAND tasknotes_tests)
endif()
