# FreeBSD port skeleton for swmcu.
#
# This is a starting point, not a ready-to-submit port. Check the current
# FreeBSD ports framework (USES=qt:6 component names, WWW, distfiles/checksums)
# and add a distinfo generated from the release archive before submitting.
#
# Build locally from the repository instead:
#   pkg install qt6-base qt6-declarative qt6-quick3d cmake ninja
#   cmake -S . -B build -G Ninja -DCMAKE_PREFIX_PATH=/usr/local

PORTNAME=	swmcu
DISTVERSION=	1.0.0
CATEGORIES=	devel
COMMENT=	Cross-platform MCU and electronics simulator with a 3D workbench
WWW=		https://swmcu.org
LICENSE=	MIT
LICENSE_FILE=	${WRKSRC}/LICENSE

USES=		cmake compiler:c++20-lang gl pkgconfig qt:6
USE_QT=		base declarative quick3d
USE_GL=		gl

CMAKE_ARGS=	-DSWMCU_BUILD_TESTS=OFF

.include <bsd.port.mk>
