CXX ?= g++
CXXFLAGS ?= -std=c++17 -O2 -Wall -Wextra -Wno-deprecated-declarations

all: gugu_patcher_host

gugu_patcher_host: gugu_http.cpp gugu_patcher.cpp gugu_patcher_cli.cpp ../gugu_avb/gugu_avb.cpp
	$(CXX) $(CXXFLAGS) -I../gugu_avb -o $@ gugu_http.cpp gugu_patcher.cpp gugu_patcher_cli.cpp ../gugu_avb/gugu_avb.cpp -lssl -lcrypto

clean:
	rm -f gugu_patcher_host
