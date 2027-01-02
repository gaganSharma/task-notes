CXX      := g++
WINDRES  := windres

BUILD_DIR := build
OBJ_DIR   := $(BUILD_DIR)/obj

TARGET      := $(BUILD_DIR)/TaskNotes.exe
TEST_TARGET := $(BUILD_DIR)/tasknotes_tests.exe

INCLUDES := -Iinclude -Iresources
DEFINES  := -DUNICODE -D_UNICODE -DWIN32_LEAN_AND_MEAN -DNOMINMAX
WARN     := -Wall -Wextra -Wpedantic
CXXFLAGS := -std=c++17 $(WARN) $(DEFINES) $(INCLUDES)

ifeq ($(BUILD),debug)
    CXXFLAGS += -g -O0
else
    CXXFLAGS += -O2 -DNDEBUG
endif

WIN_LIBS := -ldwmapi -luser32 -lgdi32 -ladvapi32 -lshell32
LDFLAGS  := -static-libgcc -static-libstdc++

CORE_SRCS := \
	src/app/AppController.cpp \
	src/config/ConfigManager.cpp \
	src/notes/MarkdownParser.cpp \
	src/notes/NotesStore.cpp \
	src/schedule/DailyScheduler.cpp \
	src/todo/TodoStore.cpp \
	src/ui/DesktopNotesWidget.cpp \
	src/ui/DailyScheduleView.cpp \
	src/ui/NotesEditorControl.cpp \
	src/ui/NotesWorkspaceView.cpp \
	src/ui/ScratchpadView.cpp \
	src/ui/DashboardWindow.cpp \
	src/ui/ScrollHelper.cpp

APP_SRCS  := src/main.cpp
TEST_SRCS := tests/test_main.cpp tests/test_todo.cpp tests/test_daily_scheduler.cpp tests/test_daily_view.cpp tests/test_markdown.cpp tests/test_notes_store.cpp tests/test_notes_view.cpp tests/test_scratchpad_view.cpp tests/test_scroll.cpp tests/test_config.cpp tests/test_desktop_notes.cpp tests/test_dashboard.cpp tests/test_app.cpp

CORE_OBJS := $(patsubst %.cpp,$(OBJ_DIR)/%.o,$(CORE_SRCS))
APP_OBJS  := $(patsubst %.cpp,$(OBJ_DIR)/%.o,$(APP_SRCS))
TEST_OBJS := $(patsubst %.cpp,$(OBJ_DIR)/%.o,$(TEST_SRCS))
RES_OBJ   := $(OBJ_DIR)/resources/TaskNotes.res.o

.PHONY: all release debug test clean

all: $(TARGET)

release:
	$(MAKE) BUILD=release all

debug:
	$(MAKE) BUILD=debug all

$(TARGET): $(CORE_OBJS) $(APP_OBJS) $(RES_OBJ)
	@if not exist "$(subst /,\,$(dir $@))" mkdir "$(subst /,\,$(dir $@))"
	$(CXX) $(CXXFLAGS) -municode -mwindows $^ -o $@ $(LDFLAGS) $(WIN_LIBS)

$(TEST_TARGET): $(CORE_OBJS) $(TEST_OBJS)
	@if not exist "$(subst /,\,$(dir $@))" mkdir "$(subst /,\,$(dir $@))"
	$(CXX) $(CXXFLAGS) $^ -o $@ $(LDFLAGS) $(WIN_LIBS)

$(OBJ_DIR)/%.o: %.cpp
	@if not exist "$(subst /,\,$(dir $@))" mkdir "$(subst /,\,$(dir $@))"
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(RES_OBJ): resources/TaskNotes.rc resources/TaskNotes.manifest resources/resource.h
	@if not exist "$(subst /,\,$(dir $@))" mkdir "$(subst /,\,$(dir $@))"
	$(WINDRES) -Iresources -D $(if $(filter debug,$(BUILD)),_DEBUG,NDEBUG) resources/TaskNotes.rc -O coff -o $@

test: $(TEST_TARGET)
	$(subst /,\,$(TEST_TARGET))

clean:
	@if exist "$(BUILD_DIR)" rmdir /s /q "$(BUILD_DIR)"
