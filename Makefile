SRCDIR ?= /opt/fpp/src
include ${SRCDIR}/makefiles/common/setup.mk
include $(SRCDIR)/makefiles/platform/*.mk

all: libfpp-stream-plugin.$(SHLIB_EXT)
debug: all

OBJECTS_fpp_stream_so += src/FPPStreamPlugin.o
LIBS_fpp_stream_so += -L${SRCDIR} -Wl,-rpath,${SRCDIR} -lfpp -ljsoncpp -lhttpserver -lcurl
CXXFLAGS_src/FPPStreamPlugin.o += -I${SRCDIR}

%.o: %.cpp Makefile
	$(CCACHE) $(CC) $(CFLAGS) $(CXXFLAGS) $(CXXFLAGS_$@) -c $< -o $@

libfpp-stream-plugin.$(SHLIB_EXT): $(OBJECTS_fpp_stream_so) ${SRCDIR}/libfpp.$(SHLIB_EXT)
	$(CCACHE) $(CC) -shared $(CFLAGS_$@) $(OBJECTS_fpp_stream_so) $(LIBS_fpp_stream_so) $(LDFLAGS) -o $@

clean:
	rm -f libfpp-stream.so libfpp-stream-plugin.so $(OBJECTS_fpp_stream_so)

