# Adapted from NetBSD pkgsrc mk/platform/Minix.mk 1.11, 2025-04-12
# https://github.com/NetBSD/pkgsrc/blob/trunk/mk/platform/Minix.mk
# OB provides ELF and its SDK via the immutable root. No X11 or IPv6.
ECHO_N?= ${ECHO} -n
PKGLOCALEDIR?= share
PS?= /bin/ps
SU?= /bin/su
TYPE?= type
DEF_UMASK?= 022
ROOT_USER?= root
ROOT_GROUP?= root
_OPSYS_SYSTEM_RPATH?= /usr/lib
_OPSYS_LIB_DIRS?= /usr/lib /lib
_OPSYS_INCLUDE_DIRS?= /usr/include
_OPSYS_HAS_INET6= no
_OPSYS_HAS_JAVA= no
_OPSYS_HAS_MANZ= no
_OPSYS_PTHREAD_AUTO= no
_OPSYS_SHLIB_TYPE= ELF
_USE_RPATH= yes
