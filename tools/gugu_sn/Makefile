CXX ?= g++
CXXFLAGS ?= -std=c++17 -O2 -Wall -Wextra -Wno-unused-parameter
LDFLAGS ?= -lcrypto

all: gugu_sn_host

gugu_sn_host: gugu_sn.cpp gugu_sn_cli.cpp gugu_sn.h
	$(CXX) $(CXXFLAGS) -o $@ gugu_sn.cpp gugu_sn_cli.cpp $(LDFLAGS)

clean:
	rm -f gugu_sn_host
