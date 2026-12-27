CXX ?= g++
CXXFLAGS ?= -std=c++17 -O2 -Wall -Wextra -Wno-unused-parameter -Wno-deprecated-declarations -I../gugu_avb
LDFLAGS ?= -lz -lcrypto

all: gugu_edl_host

gugu_edl_host: gugu_edl.cpp gugu_edl_cli.cpp gugu_edl.h ../gugu_avb/gugu_avb.cpp
	$(CXX) $(CXXFLAGS) -o $@ gugu_edl.cpp gugu_edl_cli.cpp ../gugu_avb/gugu_avb.cpp $(LDFLAGS)

clean:
	rm -f gugu_edl_host
