CXX ?= g++
CXXFLAGS ?= -std=c++17 -O2 -Wall -Wextra -Wno-deprecated-declarations

all: gugu_avb_host

gugu_avb_host: gugu_avb.cpp gugu_avb_cli.cpp gugu_avb.h gugu_avb_keys.h
	$(CXX) $(CXXFLAGS) -o $@ gugu_avb.cpp gugu_avb_cli.cpp -lcrypto

clean:
	rm -f gugu_avb_host
