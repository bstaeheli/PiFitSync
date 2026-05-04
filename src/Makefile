# PiFitSync — Docker-only build
#
# This Makefile builds the fit-sync-usb binary and its test suite.
# Deployment is Docker-only (see Dockerfile).  There are no install,
# systemd, or udev targets.

CURL_CFLAGS=$(shell pkg-config --cflags libcurl 2>/dev/null)
JSONCPP_CFLAGS=$(shell pkg-config --cflags jsoncpp 2>/dev/null)
SQLITE_CFLAGS=$(shell pkg-config --cflags sqlite3 2>/dev/null)

CURL_LIBS=$(shell pkg-config --libs libcurl 2>/dev/null)
JSONCPP_LIBS=$(shell pkg-config --libs jsoncpp 2>/dev/null)
SQLITE_LIBS=$(shell pkg-config --libs sqlite3 2>/dev/null)

UNAME_S=$(shell uname -s)

ifeq ($(strip $(CURL_LIBS)),)
CURL_LIBS=-lcurl
endif

ifeq ($(strip $(JSONCPP_LIBS)),)
JSONCPP_LIBS=-ljsoncpp
endif

ifeq ($(strip $(SQLITE_LIBS)),)
SQLITE_LIBS=-lsqlite3
endif

ifeq ($(UNAME_S),Darwin)
RT_LIBS=
else
RT_LIBS=-lrt
endif

CXXFLAGS=-Wall -Wextra -O2 -std=c++17 $(CURL_CFLAGS) $(JSONCPP_CFLAGS) $(SQLITE_CFLAGS)
CXX=g++
LDFLAGS=$(RT_LIBS)
ENDURAIN_LIBS=$(CURL_LIBS) $(JSONCPP_LIBS) $(SQLITE_LIBS)

#### non-serviceable parts below

# Common sources needed by fit-sync-usb.  The Ant*.h headers are kept
# because Storage.h uses the AntfsFileSubType enum from AntMessage.h,
# but the ANT protocol implementation (.cpp) files are no longer compiled
# — they were only required by the removed fit-sync-ant binary.
COMMON_SOURCES=LinuxUtil.cpp Storage.cpp Tools.cpp FitFile.cpp
COMMON_OBJS=$(COMMON_SOURCES:.cpp=.o)

USB_SOURCES=fit-sync-usb.cpp
USB_OBJS=$(USB_SOURCES:.cpp=.o)

USB_WORKFLOW_SOURCES=UsbSyncWorkflow.cpp
USB_WORKFLOW_OBJS=$(USB_WORKFLOW_SOURCES:.cpp=.o)

ENDURAIN_SOURCES=Endurain.cpp
ENDURAIN_OBJS=$(ENDURAIN_SOURCES:.cpp=.o)

ENDURAIN_TEST_SOURCES=EndurainTests.cpp
ENDURAIN_TEST_OBJS=$(ENDURAIN_TEST_SOURCES:.cpp=.o)

ENDURAIN_TEST_SUPPORT_SOURCES=LinuxUtil.cpp Storage.cpp FitFile.cpp
ENDURAIN_TEST_SUPPORT_OBJS=$(ENDURAIN_TEST_SUPPORT_SOURCES:.cpp=.o)

all : fit-sync-usb

test: endurain-tests
	@./endurain-tests

fit-sync-usb : $(COMMON_OBJS) $(USB_OBJS) $(USB_WORKFLOW_OBJS) $(ENDURAIN_OBJS)
	@echo "Creating $@ ..."
	@$(CXX) -o $@ $^ $(LDFLAGS) $(ENDURAIN_LIBS)

endurain-tests : $(ENDURAIN_OBJS) $(USB_WORKFLOW_OBJS) $(ENDURAIN_TEST_SUPPORT_OBJS) $(ENDURAIN_TEST_OBJS)
	@echo "Creating $@ ..."
	@$(CXX) -o $@ $^ $(LDFLAGS) $(ENDURAIN_LIBS)

clean:
	-rm -f *.o *.d fit-sync-usb endurain-tests

-include $(wildcard *.d)

%.o : %.cpp
	@echo "Compiling $@ ..."
	@$(CXX) -c -MMD -MP $(CXXFLAGS) $*.cpp -o $*.o
