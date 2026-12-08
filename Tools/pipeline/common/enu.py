"""Local east-north coordinates around an origin, as Cesium for Unreal's georeference uses them.

The route's sim frame is this tangent plane at the route's origin (X east,
Y north, Z up, metres), so anything placed by latitude and longitude through
a Cesium georeference at the same origin lands where the track says. (A map
projection such as MGA would not: its grid north is turned from true north by
the meridian convergence, about 0.2 degrees at Burleigh Heads, and its scale
is off by a few parts in ten thousand.)

Points are taken at the ellipsoid surface; over a few kilometres the frame's
up axis tilts from the local vertical by well under a tenth of a degree.
"""

import math

A = 6378137.0                # WGS84 semi-major axis, metres
F = 1.0 / 298.257223563      # WGS84 flattening
E2 = F * (2.0 - F)


def to_ecef(lat, lon, height=0.0):
    phi, lam = math.radians(lat), math.radians(lon)
    n = A / math.sqrt(1.0 - E2 * math.sin(phi) ** 2)
    return ((n + height) * math.cos(phi) * math.cos(lam),
            (n + height) * math.cos(phi) * math.sin(lam),
            (n * (1.0 - E2) + height) * math.sin(phi))


def make_local(lat0, lon0):
    """A function (lat, lon) -> (east, north, up) metres from (lat0, lon0)."""
    x0, y0, z0 = to_ecef(lat0, lon0)
    phi, lam = math.radians(lat0), math.radians(lon0)
    sp, cp, sl, cl = math.sin(phi), math.cos(phi), math.sin(lam), math.cos(lam)

    def local(lat, lon):
        x, y, z = to_ecef(lat, lon)
        dx, dy, dz = x - x0, y - y0, z - z0
        east = -sl * dx + cl * dy
        north = -sp * cl * dx - sp * sl * dy + cp * dz
        up = cp * cl * dx + cp * sl * dy + sp * dz
        return east, north, up

    return local


def make_inverse(lat0, lon0):
    """A function (east, north) -> (lat, lon), the inverse of make_local at the ellipsoid surface."""
    x0, y0, z0 = to_ecef(lat0, lon0)
    phi, lam = math.radians(lat0), math.radians(lon0)
    sp, cp, sl, cl = math.sin(phi), math.cos(phi), math.sin(lam), math.cos(lam)

    def geodetic(east, north, up=0.0):
        # Back to ECEF along the tangent plane's axes, then to latitude and longitude (Bowring).
        x = x0 - sl * east - sp * cl * north + cp * cl * up
        y = y0 + cl * east - sp * sl * north + cp * sl * up
        z = z0 + cp * north + sp * up
        lon = math.atan2(y, x)
        p = math.hypot(x, y)
        b = A * (1.0 - F)
        ep2 = (A * A - b * b) / (b * b)
        theta = math.atan2(z * A, p * b)
        lat = math.atan2(z + ep2 * b * math.sin(theta) ** 3, p - E2 * A * math.cos(theta) ** 3)
        # The tangent plane sits above the ellipsoid away from the origin; dropping to its surface
        # along the normal moves the point only negligibly over a few kilometres.
        return math.degrees(lat), math.degrees(lon)

    return geodetic
