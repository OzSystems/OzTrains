"""Latitude and longitude to MGA zone 56 (GDA2020, EPSG:7856), in metres.

Transverse Mercator on the GRS80 ellipsoid by Krueger's series, good to well
under a millimetre across the zone. Standard library only, so the pipeline
needs nothing installed.

OpenStreetMap coordinates are WGS84. For our purposes WGS84 and GDA2020 agree
to within a few tens of centimetres around 2020, which is inside OSM's own
accuracy, so no datum shift is applied.
"""

import math

# GRS80
_A = 6378137.0
_F = 1 / 298.257222101

# MGA zone 56
_CENTRAL_MERIDIAN = math.radians(153.0)
_K0 = 0.9996
_FALSE_EASTING = 500000.0
_FALSE_NORTHING = 10000000.0

_N = _F / (2 - _F)
_A_RECT = _A / (1 + _N) * (1 + _N ** 2 / 4 + _N ** 4 / 64 + _N ** 6 / 256)
_ALPHA = (
    _N / 2 - 2 * _N ** 2 / 3 + 5 * _N ** 3 / 16 + 41 * _N ** 4 / 180 - 127 * _N ** 5 / 288 + 7891 * _N ** 6 / 37800,
    13 * _N ** 2 / 48 - 3 * _N ** 3 / 5 + 557 * _N ** 4 / 1440 + 281 * _N ** 5 / 630 - 1983433 * _N ** 6 / 1935360,
    61 * _N ** 3 / 240 - 103 * _N ** 4 / 140 + 15061 * _N ** 5 / 26880 + 167603 * _N ** 6 / 181440,
    49561 * _N ** 4 / 161280 - 179 * _N ** 5 / 168 + 6601661 * _N ** 6 / 7257600,
    34729 * _N ** 5 / 80640 - 3418889 * _N ** 6 / 1995840,
    212378941 * _N ** 6 / 319334400,
)
_E = math.sqrt(_F * (2 - _F))


def to_mga56(lat, lon):
    """(easting, northing) in metres for a latitude and longitude in degrees."""
    phi = math.radians(lat)
    lam = math.radians(lon) - _CENTRAL_MERIDIAN

    t = math.sinh(math.atanh(math.sin(phi)) - _E * math.atanh(_E * math.sin(phi)))
    xi_prime = math.atan2(t, math.cos(lam))
    eta_prime = math.atanh(math.sin(lam) / math.sqrt(1 + t * t))

    xi = xi_prime + sum(a * math.sin(2 * j * xi_prime) * math.cosh(2 * j * eta_prime) for j, a in enumerate(_ALPHA, start=1))
    eta = eta_prime + sum(a * math.cos(2 * j * xi_prime) * math.sinh(2 * j * eta_prime) for j, a in enumerate(_ALPHA, start=1))

    return _FALSE_EASTING + _K0 * _A_RECT * eta, _FALSE_NORTHING + _K0 * _A_RECT * xi


if __name__ == "__main__":
    # A published MGA2020 check point would go here; this is a sanity check
    # that the central meridian maps to the false easting.
    e, n = to_mga56(-28.0, 153.0)
    assert abs(e - 500000.0) < 1e-6, e
    print(f"-28, 153 -> {e:.3f} E, {n:.3f} N")
