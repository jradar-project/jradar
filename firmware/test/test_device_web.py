#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
"""Tests the web interface of the board. Needs test mode with a known password:
python firmware/test/test_device_web.py PASSWORD
"""
import http.client
import json
import os
import re
import sys
import time

import serial

password = sys.argv[1]
if os.environ.get("HOST"):  # leaves the serial port free for watching
    host = os.environ["HOST"]
else:
    with serial.Serial("/dev/ttyUSB0", 115200, timeout=1) as s:
        s.reset_input_buffer()
        s.write(b"ip\n")
        host = re.search(r"ip (\d+\.\d+\.\d+\.\d+)", s.read(200).decode("utf-8", "replace"))[1]


def call(method, path, body=None, cookie=None, kind="application/json"):
    c = http.client.HTTPConnection(host, timeout=8)
    headers = {"Cookie": cookie} if cookie else {}
    if body is not None:
        headers["Content-Type"] = kind
        body = body if isinstance(body, str) else json.dumps(body)
    c.request(method, path, body, headers)
    r = c.getresponse()
    data = r.read()
    c.close()
    return r, data


def expect(name, response, status):
    ok = response[0].status == status
    print("ok    " if ok else "FAILED", name, response[0].status)
    if not ok:
        print("      ", response[1][:200])
    expect.failed += not ok


expect.failed = 0
r = call("GET", "/")
expect("page", r, 200)
assert r[0].getheader("Content-Encoding") == "gzip"
view = {"lat": 48.3538, "lon": 11.7861, "range": 25, "low": 0, "high": 100}
expect("state without login", call("GET", "/api/state"), 401)
expect("view without login", call("POST", "/api/view", view), 401)
expect("restart without login", call("POST", "/api/restart", {}), 401)
expect("factory settings without login", call("POST", "/api/reset", {"password": password}), 401)
expect("invented cookie", call("GET", "/api/state", cookie="session=" + "0" * 32), 401)
expect("empty cookie", call("GET", "/api/state", cookie="session="), 401)
expect("unknown path", call("GET", "/x"), 404)
expect("wrong password", call("POST", "/api/login", {"password": "wrong"}), 403)
start = time.monotonic()
r = call("POST", "/api/login", {"password": password})
print(f"       login took {time.monotonic() - start:.2f} s")
expect("login", r, 200)
cookie = r[0].getheader("Set-Cookie")
assert "HttpOnly" in cookie and "SameSite=Strict" in cookie
cookie = cookie.split(";")[0]
r = call("GET", "/api/state", cookie=cookie)
expect("state", r, 200)
expect("view", call("POST", "/api/view", view, cookie), 200)
time.sleep(1)
now = json.loads(call("GET", "/api/state", cookie=cookie)[1])["view"]
print("ok    " if all(abs(now[k] - view[k]) < 1e-3 for k in view) else "FAILED", "view was taken over")
for name, change in {"latitude": {"lat": 91}, "text": {"lat": "x"}, "null": {"lon": None},
                     "range": {"range": 5000}, "order": {"low": 100}, "negative": {"low": -5}}.items():
    expect("invalid " + name, call("POST", "/api/view", {**view, **change}, cookie), 400)
expect("broken JSON", call("POST", "/api/view", "{", cookie), 400)
try:  # the board may close the connection without reading everything
    expect("too long", call("POST", "/api/view", " " * 2000, cookie), 400)
except ConnectionError:
    print("ok     too long: connection closed")
expect("form of another site", call("POST", "/api/view", "a=b", cookie, "text/plain"), 400)
start = time.monotonic()
for _ in range(20):
    assert call("GET", "/api/state", cookie=cookie)[0].status == 200
print(f"       state takes {(time.monotonic() - start) / 20 * 1000:.0f} ms")
expect("view with a place", call("POST", "/api/view", {**view, "place": "EDDM/MUC"}, cookie), 200)
time.sleep(1)
now = json.loads(call("GET", "/api/state", cookie=cookie)[1])["view"]
print("ok    " if now["place"] == "EDDM/MUC" else "FAILED", "name of the center", now["place"])
expect.failed += now["place"] != "EDDM/MUC"
expect("view with a long name", call("POST", "/api/view", {**view, "place": "ü\n" * 40}, cookie), 200)
expect("view without a place", call("POST", "/api/view", view, cookie), 200)
time.sleep(1)
now = json.loads(call("GET", "/api/state", cookie=cookie)[1])["view"]
print("ok    " if now["place"] == "" else "FAILED", "name is gone with new coordinates")
expect.failed += now["place"] != ""
expect("favorites without login", call("GET", "/api/favorites"), 401)
place = {"name": "München", "lat": 48.35, "lon": 11.79, "range": 25, "low": 0, "high": 100, "rings": False, "place": "Freising"}
flight = {"name": "Flug", "kind": "flight", "target": "DLH123"}


def favorites():
    r = call("GET", "/api/favorites", cookie=cookie)
    assert r[0].status == 200, r[1]
    return json.loads(r[1])


now = favorites()
assert now["views"] == [] and now["traffic"] == [], "test mode starts without favorites"
expect("save view", call("POST", "/api/views", place, cookie), 200)
expect("save ground view", call("POST", "/api/views", {**place, "name": "Ground", "low": -1, "high": -1}, cookie), 200)
expect("save flight", call("POST", "/api/traffic", flight, cookie), 200)
now = favorites()
good = ([v["name"] for v in now["views"]] == ["Ground", "München"] and now["views"][1]["rings"] is False
        and now["views"][1]["place"] == "Freising"
        and now["traffic"][0]["target"] == "DLH123" and now["traffic"][0]["marked"] is True)
print("ok    " if good else "FAILED", "lists", now if not good else "")
expect.failed += not good
view_id, traffic_id = now["views"][1]["id"], now["traffic"][0]["id"]
expect("change view", call("POST", "/api/views", {**place, "id": view_id, "range": 10}, cookie), 200)
expect("unmark", call("POST", "/api/traffic", {**flight, "id": traffic_id, "marked": False}, cookie), 200)
assert favorites()["traffic"][0]["marked"] is False
expect("change unknown view", call("POST", "/api/views", {**place, "id": 999}, cookie), 409)
for name, bad in {"no name": {"name": ""}, "long name": {"name": "ü" * 20}, "no position": {"lat": None},
                  "range": {"range": 0.1}, "band 0 to 0": {"low": 0, "high": 0}, "band -5": {"low": -5}}.items():
    expect("invalid view: " + name, call("POST", "/api/views", {**place, **bad}, cookie), 400)
for bad in ("", "A", "DLH 12", "dlh12", "X" * 11, "../x", "X" * 50):
    expect(f"invalid callsign {bad[:12]!r}", call("POST", "/api/traffic", {**flight, "target": bad}, cookie), 400)
expect("invalid kind", call("POST", "/api/traffic", {**flight, "kind": "place"}, cookie), 400)
expect("show view", call("POST", "/api/favorites/show", {"list": "views", "id": view_id}, cookie), 200)
time.sleep(1)
got = json.loads(call("GET", "/api/state", cookie=cookie)[1])
good = abs(got["view"]["lat"] - 48.35) < 1e-3 and got["view"]["range"] == 10 and got["rings"] is False
print("ok    " if good else "FAILED", "view is shown with its display options")
expect.failed += not good
expect("show unknown", call("POST", "/api/favorites/show", {"list": "views", "id": 999}, cookie), 404)
for kind, entry in (("views", place), ("traffic", flight)):
    have = len(favorites()[kind])
    for i in range(20 - have):
        assert call("POST", "/api/" + kind, {**entry, "name": "x" * 25 + str(i)}, cookie)[0].status == 200
    expect(kind + " full", call("POST", "/api/" + kind, entry, cookie), 409)
    for f in favorites()[kind]:
        assert call("POST", "/api/favorites/delete", {"list": kind, "id": f["id"]}, cookie)[0].status == 200
    assert favorites()[kind] == []
print("ok     deleted all")
expect("only traffic", call("POST", "/api/display", {"trafficOnly": True}, cookie), 200)
time.sleep(1)
assert json.loads(call("GET", "/api/state", cookie=cookie)[1])["trafficOnly"] is True
expect("all traffic", call("POST", "/api/display", {"trafficOnly": False}, cookie), 200)
expect("plus zooms in", call("POST", "/api/display", {"plusZoomsIn": True}, cookie), 200)
time.sleep(1)
assert json.loads(call("GET", "/api/state", cookie=cookie)[1])["plusZoomsIn"] is True
expect("arrows", call("POST", "/api/display", {"planes": False}, cookie), 200)
time.sleep(1)
assert json.loads(call("GET", "/api/state", cookie=cookie)[1])["planes"] is False
expect("planes", call("POST", "/api/display", {"planes": True}, cookie), 200)
expect("colors", call("POST", "/api/display", {"aircraftColor": 9, "ringColor": 12}, cookie), 200)
time.sleep(1)
now = json.loads(call("GET", "/api/state", cookie=cookie)[1])
assert (now["aircraftColor"], now["ringColor"]) == (9, 12)
expect("color invalid", call("POST", "/api/display", {"aircraftColor": 17}, cookie), 400)
expect("color negative", call("POST", "/api/display", {"ringColor": -1}, cookie), 400)
expect("colors of the theme", call("POST", "/api/display", {"aircraftColor": 0, "ringColor": 0}, cookie), 200)
for change, key, want in (({"theme": 1}, "theme", 1), ({"theme": 0}, "theme", 0), ({"layer": 8, "mode": 2}, "layers", [0] * 8 + [2]),
                          ({"layer": 8, "mode": 0}, "layers", [0] * 9)):
    expect(f"{change}", call("POST", "/api/display", change, cookie), 200)
    time.sleep(1)
    got = json.loads(call("GET", "/api/state", cookie=cookie)[1])[key]
    print("ok    " if got == want else "FAILED", key, got)
    expect.failed += got != want
for bad in ({"theme": 3}, {"theme": "x"}, {"layer": 9, "mode": 1}, {"layer": 0, "mode": 3}, {"layer": 0}):
    expect(f"invalid {bad}", call("POST", "/api/display", bad, cookie), 400)
expect("plus larger", call("POST", "/api/display", {"plusZoomsIn": False}, cookie), 200)
expect("emergency without login", call("POST", "/api/emergency", {"distance": 500}), 401)
expect("emergency", call("POST", "/api/emergency", {"distance": 500}, cookie), 200)
expect("emergency invalid", call("POST", "/api/emergency", {"distance": 7}, cookie), 400)
time.sleep(1)
assert json.loads(call("GET", "/api/state", cookie=cookie)[1])["emergencyNm"] == 500
expect("follow an emergency that is over", call("POST", "/api/emergency", {"show": "000000"}, cookie), 404)
assert isinstance(json.loads(call("GET", "/api/state", cookie=cookie)[1])["emergencies"], list)
expect("emergency off", call("POST", "/api/emergency", {"distance": 0}, cookie), 200)
expect("rings without login", call("POST", "/api/display", {"rings": False}), 401)
expect("rings off", call("POST", "/api/display", {"rings": False}, cookie), 200)
expect("rings invalid", call("POST", "/api/display", {"rings": "x"}, cookie), 400)
time.sleep(1)
assert json.loads(call("GET", "/api/state", cookie=cookie)[1])["rings"] is False
expect("rings on", call("POST", "/api/display", {"rings": True}, cookie), 200)
expect("places without login", call("POST", "/api/places", {"text": "EDDF"}), 401)
expect("places: too short", call("POST", "/api/places", {"text": "E"}, cookie), 400)
expect("places: too long", call("POST", "/api/places", {"text": "E" * 41}, cookie), 400)
for text, first in {"EDDF": "EDDF/FRA", "ham": "EDDH/HAM", "München": "Mu", "frankfurt am m": "EDDF/FRA", "qqqq": None}.items():
    start = time.monotonic()
    r = call("POST", "/api/places", {"text": text}, cookie)
    hits = json.loads(r[1]).get("list", [])
    good = r[0].status == 200 and (hits[0]["title"].startswith(first) if first else not hits)
    print("ok    " if good else "FAILED", f"places: {text}: {[h['title'] for h in hits]} {(time.monotonic() - start) * 1000:.0f} ms")
    expect.failed += not good
expect("update without login", call("GET", "/api/update"), 401)
expect("update action without login", call("POST", "/api/update", {"action": "check"}), 401)
r = call("GET", "/api/update", cookie=cookie)
expect("update", r, 200)
before = json.loads(r[1])
print("       ", {k: before[k] for k in ("state", "running", "possible", "card", "daily", "test")})
for bad in ({}, {"action": "x"}, {"daily": "x"}, {"action": 1}):
    expect(f"update: invalid {bad}", call("POST", "/api/update", bad, cookie), 400)
expect("update: daily off", call("POST", "/api/update", {"daily": False}, cookie), 200)
assert json.loads(call("GET", "/api/update", cookie=cookie)[1])["daily"] is False
expect("update: as before", call("POST", "/api/update", {"daily": before["daily"]}, cookie), 200)
expect("search without login", call("POST", "/api/search", {"text": "LH123"}), 401)
expect("invalid search", call("POST", "/api/search", {"text": "../x"}, cookie), 400)
if len(sys.argv) > 2:  # something that is in the air right now
    expect("search", call("POST", "/api/search", {"text": sys.argv[2]}, cookie), 200)
    found = {"running": True}
    start = time.monotonic()
    while found["running"] and time.monotonic() - start < 25:
        time.sleep(0.5)
        found = json.loads(call("GET", "/api/search", cookie=cookie)[1])
    print("       found", [a["callsign"] for a in found["list"]], f"after {time.monotonic() - start:.1f} s")
    expect("show unknown hit", call("POST", "/api/search/show", {"hex": "nope"}, cookie), 404)
    expect("show hit", call("POST", "/api/search/show", {"hex": found["list"][0]["hex"]}, cookie), 200)
    time.sleep(1)
    state = json.loads(call("GET", "/api/state", cookie=cookie)[1])
    print("ok    " if state["view"]["following"] else "FAILED", "device follows the hit")
expect("factory settings: wrong password", call("POST", "/api/reset", {"password": "wrong"}, cookie), 403)
expect("logout", call("POST", "/api/logout", {}, cookie), 200)
expect("state after logout", call("GET", "/api/state", cookie=cookie), 401)
# With the one before it is the third failure.
for _ in range(2):
    last = call("POST", "/api/login", {"password": "wrong"})
expect("blocked after three failures", call("POST", "/api/login", {"password": password}), 429)
time.sleep(2.5)
expect("login after waiting", call("POST", "/api/login", {"password": password}), 200)
print("failed:", expect.failed)
