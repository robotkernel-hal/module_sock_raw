ACLOCAL_AMFLAGS = -I m4

lib_LTLIBRARIES = libmodule_sock_raw.la

libmodule_sock_raw_la_SOURCES  = sock_raw.cpp

libmodule_sock_raw_la_CXXFLAGS = -Wall -Wno-deprecated-declarations -I$(srcdir) -I$(builddir) \
                                 @ROBOTKERNEL_CFLAGS@ 

libmodule_sock_raw_la_LDFLAGS  = -Wall -release $(PACKAGE_VERSION)

