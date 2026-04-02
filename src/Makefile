#CXXFLAGS=-Wall -Wextra -g -std=c++1y -I/usr/local/include/libusb-1.0
CURL_CFLAGS=$(shell pkg-config --cflags libcurl 2>/dev/null)
JSONCPP_CFLAGS=$(shell pkg-config --cflags jsoncpp 2>/dev/null)
SQLITE_CFLAGS=$(shell pkg-config --cflags sqlite3 2>/dev/null)
LIBUSB_CFLAGS=$(shell pkg-config --cflags libusb-1.0 2>/dev/null)

CURL_LIBS=$(shell pkg-config --libs libcurl 2>/dev/null)
JSONCPP_LIBS=$(shell pkg-config --libs jsoncpp 2>/dev/null)
SQLITE_LIBS=$(shell pkg-config --libs sqlite3 2>/dev/null)
LIBUSB_LIBS=$(shell pkg-config --libs libusb-1.0 2>/dev/null)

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

ifeq ($(strip $(LIBUSB_CFLAGS)),)
LIBUSB_CFLAGS=-I/usr/include/libusb-1.0
endif

ifeq ($(strip $(LIBUSB_LIBS)),)
LIBUSB_LIBS=-lusb-1.0
endif

ifeq ($(UNAME_S),Darwin)
RT_LIBS=
else
RT_LIBS=-lrt
endif

CXXFLAGS=-Wall -Wextra -O2 -std=c++17 $(LIBUSB_CFLAGS) $(CURL_CFLAGS) $(JSONCPP_CFLAGS) $(SQLITE_CFLAGS)
CXX=g++
LDFLAGS=$(LIBUSB_LIBS) $(RT_LIBS)
ENDURAIN_LIBS=$(CURL_LIBS) $(JSONCPP_LIBS) $(SQLITE_LIBS)
INSTALL=install
SED=sed
PREFIX=/usr/local

## Don't make the mount point the same as the volume label
## (e.g. /media/garmin), as systemd will attempt to automount it and will
## fail.
GARMIN_MOUNT_POINT=/media/garmin-edge

# NOTE DESTDIR can be specified on the command line

#### non serviceable parts bellow

BINDIR=$(PREFIX)/libexec/fit-sync
ETCDIR=/etc/fit-sync
STATEDIR=/var/lib/fit-sync
ARCHIVEDIR=$(STATEDIR)/FitSync
RWGPSDIR=$(STATEDIR)/RwgpsSync
RUNTIMEDIR=/run/fit-sync
UDEVDIR=/etc/udev/rules.d
SYSTEMDDIR=/etc/systemd/system

COMMON_SOURCES=LinuxUtil.cpp Storage.cpp Tools.cpp AntMessage.cpp	\
		AntReadWrite.cpp AntStick.cpp AntfsSync.cpp FitFile.cpp
COMMON_OBJS=$(COMMON_SOURCES:.cpp=.o)

ANT_SOURCES=fit-sync-ant.cpp
ANT_OBJS=$(ANT_SOURCES:.cpp=.o)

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

TARGETS= fit-sync-ant			\
	fit-sync-usb			\
	fit-sync-epo.py 		\
	99-fit-sync.rules 		\
	fit-sync-setup.service		\
	fit-sync-ant.service 		\
	fit-sync-usb.service 		\
	fit-sync-epo.service		\
	mount-garmin@.service 		\
	mount-fr945.service		\
	sync-fr945.service		\
	mount-fr965.service		\
	sync-fr965.service		\
	mount-fenix7pro.service		\
	sync-fenix7pro.service		\
	mount-edge540.service		\
	sync-edge540.service		\
	mount-edge840.service		\
	sync-edge840.service		\
	mount-bolt.service 		\
	sync-bolt.service 		\
	rwgps-sync-settings.json 	\
	rwgps-sync.service 		\
	rwgps-sync.timer

all : $(TARGETS)

test: endurain-tests
	@./endurain-tests

fit-sync-ant : $(COMMON_OBJS) $(ANT_OBJS)
	@echo "Creating $@ ..."
	@$(CXX) -o $@ $^ $(LDFLAGS)

fit-sync-usb : $(COMMON_OBJS) $(USB_OBJS) $(USB_WORKFLOW_OBJS) $(ENDURAIN_OBJS)
	@echo "Creating $@ ..."
	@$(CXX) -o $@ $^ $(LDFLAGS) $(ENDURAIN_LIBS)

endurain-tests : $(ENDURAIN_OBJS) $(USB_WORKFLOW_OBJS) $(ENDURAIN_TEST_SUPPORT_OBJS) $(ENDURAIN_TEST_OBJS)
	@echo "Creating $@ ..."
	@$(CXX) -o $@ $^ $(LDFLAGS) $(ENDURAIN_LIBS)

clean:
	-rm *.o *.d
	-rm fit-sync-ant fit-sync-usb endurain-tests 99-fit-sync.rules
	-rm fit-sync-setup.service fit-sync-usb.service fit-sync-epo.service
	-rm fit-sync-ant.service
	-rm mount-fr945.service sync-fr945.service
	-rm mount-fr965.service sync-fr965.service
	-rm mount-fenix7pro.service sync-fenix7pro.service
	-rm mount-edge540.service sync-edge540.service
	-rm mount-edge840.service sync-edge840.service
	-rm mount-bolt.service sync-bolt.service
	-rm rwgps-sync.service rwgps-sync-settings.json

install: $(TARGETS)
	$(INSTALL) -d -m 755 $(DESTDIR)$(BINDIR)
	$(INSTALL) -d -m 755 $(DESTDIR)$(UDEVDIR)
	$(INSTALL) -d -m 755 $(DESTDIR)$(SYSTEMDDIR)
	$(INSTALL) -d -m 700 $(DESTDIR)$(ETCDIR)
	$(INSTALL) -d -m 750 $(DESTDIR)$(STATEDIR)
	$(INSTALL) -d -m 750 $(DESTDIR)$(ARCHIVEDIR)
	$(INSTALL) -d -m 750 $(DESTDIR)$(RWGPSDIR)
	$(INSTALL) -d -m 750 $(DESTDIR)$(RWGPSDIR)/GPX
	$(INSTALL) -d -m 750 $(DESTDIR)$(RWGPSDIR)/Json
	$(INSTALL) -d -m 755 $(DESTDIR)$(RUNTIMEDIR)
	$(INSTALL) -d -m 755 $(DESTDIR)/media/garmin-edge
	$(INSTALL) -d -m 755 $(DESTDIR)/media/fr945
	$(INSTALL) -d -m 755 $(DESTDIR)/media/fr965
	$(INSTALL) -d -m 755 $(DESTDIR)/media/fenix7pro
	$(INSTALL) -d -m 755 $(DESTDIR)/media/edge540
	$(INSTALL) -d -m 755 $(DESTDIR)/media/edge840
	$(INSTALL) -d -m 755 $(DESTDIR)/media/bolt
	$(INSTALL) --strip fit-sync-ant $(DESTDIR)$(BINDIR)
	$(INSTALL) --strip fit-sync-usb $(DESTDIR)$(BINDIR)
	$(INSTALL) -m 755 fit-sync-epo.py $(DESTDIR)$(BINDIR)/fit-sync-epo
	$(INSTALL) -m 755 rwgps-sync.py $(DESTDIR)$(BINDIR)/rwgps-sync
	$(INSTALL) -m 600 rwgps-sync-settings.json $(DESTDIR)$(ETCDIR)/
	$(INSTALL) -m 755 mount-fr945.sh $(DESTDIR)$(BINDIR)/mount-fr945
	$(INSTALL) -m 755 mount-fr965.sh $(DESTDIR)$(BINDIR)/mount-fr965
	$(INSTALL) -m 755 mount-fenix7pro.sh $(DESTDIR)$(BINDIR)/mount-fenix7pro
	$(INSTALL) -m 755 mount-edge540.sh $(DESTDIR)$(BINDIR)/mount-edge540
	$(INSTALL) -m 755 mount-edge840.sh $(DESTDIR)$(BINDIR)/mount-edge840
	$(INSTALL) -m 755 mount-bolt.sh $(DESTDIR)$(BINDIR)/mount-bolt
	$(INSTALL) -m 755 on-mtp-added.sh $(DESTDIR)$(BINDIR)/on-mtp-added
	$(INSTALL) -m 755 on-mtp-removed.sh $(DESTDIR)$(BINDIR)/on-mtp-removed
	$(INSTALL) -m 644 99-fit-sync.rules $(DESTDIR)$(UDEVDIR)
	$(INSTALL) -m 644 fit-sync-setup.service $(DESTDIR)$(SYSTEMDDIR)
	$(INSTALL) -m 644 fit-sync-usb.service $(DESTDIR)$(SYSTEMDDIR)
	$(INSTALL) -m 644 fit-sync-ant.service $(DESTDIR)$(SYSTEMDDIR)
	$(INSTALL) -m 644 fit-sync-epo.service $(DESTDIR)$(SYSTEMDDIR)
	$(INSTALL) -m 644 mount-garmin@.service $(DESTDIR)$(SYSTEMDDIR)
	$(INSTALL) -m 644 mount-fr945.service $(DESTDIR)$(SYSTEMDDIR)
	$(INSTALL) -m 644 sync-fr945.service $(DESTDIR)$(SYSTEMDDIR)
	$(INSTALL) -m 644 mount-fr965.service $(DESTDIR)$(SYSTEMDDIR)
	$(INSTALL) -m 644 sync-fr965.service $(DESTDIR)$(SYSTEMDDIR)
	$(INSTALL) -m 644 mount-fenix7pro.service $(DESTDIR)$(SYSTEMDDIR)
	$(INSTALL) -m 644 sync-fenix7pro.service $(DESTDIR)$(SYSTEMDDIR)
	$(INSTALL) -m 644 mount-edge540.service $(DESTDIR)$(SYSTEMDDIR)
	$(INSTALL) -m 644 sync-edge540.service $(DESTDIR)$(SYSTEMDDIR)
	$(INSTALL) -m 644 mount-edge840.service $(DESTDIR)$(SYSTEMDDIR)
	$(INSTALL) -m 644 sync-edge840.service $(DESTDIR)$(SYSTEMDDIR)
	$(INSTALL) -m 644 mount-bolt.service $(DESTDIR)$(SYSTEMDDIR)
	$(INSTALL) -m 644 sync-bolt.service $(DESTDIR)$(SYSTEMDDIR)
	$(INSTALL) -m 644 rwgps-sync.service $(DESTDIR)$(SYSTEMDDIR)
	$(INSTALL) -m 644 rwgps-sync.timer $(DESTDIR)$(SYSTEMDDIR)
ifeq ($(strip $(DESTDIR)),)
	systemctl daemon-reload
	systemctl enable fit-sync-setup.service
	systemctl enable rwgps-sync.timer
	systemctl start rwgps-sync.timer
	# 25/06/11 Don't enable the fit-sync-ant service, as I have no devices
	# that use it systemctl enable fit-sync-ant.service
	udevadm control --reload-rules
	udevadm trigger --action=change # process any changes to the udev rules...
endif

-include $(OBJS:.o=.d)

%.o : %.cpp
	@echo "Compiling $@ ..."
	@$(CXX) -c -MMD -MP $(CXXFLAGS) $*.cpp -o $*.o

% : %.in
	@echo "Creating $@ ..."
	@$(SED) -e "s+@@PREFIX@@+$(PREFIX)+"		\
		-e "s+@@BINDIR@@+$(BINDIR)+"		\
		-e "s+@@ETCDIR@@+$(ETCDIR)+"		\
		-e "s+@@GARMIN_MOUNT_POINT@@+$(GARMIN_MOUNT_POINT)+" \
		-e "s+@@RWGPS_SYNC_API_KEY@@+$(RWGPS_SYNC_API_KEY)+" \
		-e "s+@@RWGPS_SYNC_USER_EMAIL@@+$(RWGPS_SYNC_USER_EMAIL)+" 	\
		-e "s+@@RWGPS_SYNC_USER_PASSWORD@@+$(RWGPS_SYNC_USER_PASSWORD)+" \
		-e "s+@@STATE_DIR@@+$(STATEDIR)+" \
		-e "s+@@ARCHIVE_DIR@@+$(ARCHIVEDIR)+" \
		-e "s+@@RUNTIME_DIR@@+$(RUNTIMEDIR)+" \
		-e "s+@@RWGPS_DIR@@+$(RWGPSDIR)+" \
		$^ > $@
