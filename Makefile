# Native Windows build with MinGW-w64. Project .c files use C++17.
SHELL := cmd.exe
.SHELLFLAGS := /C
SDL := vendor/SDL2-2.32.10/x86_64-w64-mingw32
IMGUI := vendor/imgui
CPPFLAGS := -Isrc -I$(IMGUI) -I$(IMGUI)/backends -I$(SDL)/include/SDL2 \
            -D_WIN32_WINNT=0x0601 -DNOMINMAX -DWIN32_LEAN_AND_MEAN
CXXFLAGS := -std=c++17 -O2 -Wall -Wextra -MMD -MP
LDLIBS := $(SDL)/lib/libSDL2.dll.a -lopengl32 -lgdi32 -limm32 -lshell32 \
          -liphlpapi -lws2_32 -lcomdlg32 -ladvapi32 -luser32
GUI := $(addprefix build/,imgui.o imgui_draw.o imgui_tables.o imgui_widgets.o \
       imgui_impl_sdl2.o imgui_impl_opengl3.o)
CORE := $(addprefix build/,model.o config.o ping.o proc.o session.o worker.o)
APP := $(addprefix build/,app.o app_ui.o chart.o desktop.o)
.PHONY: all clean run test smoke
all: bin/ping_monitor.exe bin/SDL2.dll

bin/ping_monitor.exe: build/main.o $(APP) $(CORE) $(GUI) Makefile | bin
	$(CXX) -mwindows -static -o $@ $(filter %.o,$^) $(LDLIBS)

build/tests.exe: build/tests.o $(CORE) $(APP) $(GUI) Makefile | build
	$(CXX) -static -o $@ $(filter %.o,$^) $(LDLIBS)

test: build/tests.exe build/SDL2.dll
	build\tests.exe

build/smoke.o: src/main.c tests/smoke.h Makefile | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -DMONITOR_SMOKE_TEST -x c++ -c $< -o $@

build/smoke.exe: build/smoke.o $(CORE) $(APP) $(GUI) Makefile | build
	$(CXX) -static -o $@ $(filter %.o,$^) $(LDLIBS) -lpsapi

smoke: build/smoke.exe build/SDL2.dll
	build\smoke.exe

run: all
	bin\ping_monitor.exe

build/SDL2.dll: $(SDL)/bin/SDL2.dll | build
	copy /Y "$(subst /,\,$<)" "build\SDL2.dll"

bin/SDL2.dll: $(SDL)/bin/SDL2.dll | bin
	copy /Y "$(subst /,\,$<)" "bin\SDL2.dll"

build bin:
	if not exist $@ mkdir $@

build/%.o: src/%.c Makefile | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -x c++ -c $< -o $@

vpath %.cpp src tests $(IMGUI) $(IMGUI)/backends
build/%.o: %.cpp Makefile | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c $< -o $@

clean:
	if exist build\*.o del /Q build\*.o build\*.d
	if exist build\tests.exe del /Q build\tests.exe
	if exist build\smoke.exe del /Q build\smoke.exe
	if exist bin\ping_monitor.exe del /Q bin\ping_monitor.exe

-include $(wildcard build/*.d)
