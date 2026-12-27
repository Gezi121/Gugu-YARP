CXX ?= clang++
CXXFLAGS ?= -std=c++17 -O2 -Wall -Wextra -pthread

all: app_process_host screencap_host input_host

app_process_host: scrcpy_app_process.cpp
	$(CXX) $(CXXFLAGS) -o $@ $<

screencap_host: screencap.cpp
	$(CXX) $(CXXFLAGS) -o $@ $< -lz

input_host: input.cpp
	$(CXX) $(CXXFLAGS) -o $@ $<

clean:
	rm -f app_process_host screencap_host input_host
