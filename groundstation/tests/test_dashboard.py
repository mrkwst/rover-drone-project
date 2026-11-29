"""Smoke-tests voor dashboard.py (issue #25)."""

import json

import dashboard


def test_build_cmd_basic():
    cmd = json.loads(dashboard.build_cmd(None, False))
    assert cmd == {"T": 0, "S": 0, "M": 1}


def test_build_cmd_step():
    cmd = json.loads(dashboard.build_cmd(200, False))
    assert cmd["step"] == 200
    assert cmd["M"] == 1
    assert "ramp" not in cmd


def test_build_cmd_ramp_and_estop_clear():
    cmd = json.loads(dashboard.build_cmd(None, True, estop_clear=True))
    assert cmd["ramp"] == 1
    assert cmd["M"] == 2


def test_store_add_and_snapshot():
    store = dashboard.Store(maxlen=10)
    store.add(json.dumps({
        "t": 1000, "dF": 45, "dR": 120, "bat": 7.8,
        "spd": {"setL": 200, "L": 199, "setR": 200, "R": 198,
                "pwmL": 300, "pwmR": 300, "outL": 320, "outR": 320},
        "mode": 1, "estop": False, "sim": True,
        "obst": {"F": False, "R": False, "on": True},
    }))
    assert store.count == 1
    t, d, last = store.snapshot()
    assert t == [1.0]
    assert d["setL"] == [200]
    assert d["L"] == [199]
    assert d["outL"] == [320]
    assert last["mode"] == 1
    assert last["sim"] is True


def test_store_out_falls_back_to_pwm():
    store = dashboard.Store(maxlen=5)
    store.add(json.dumps({"t": 0, "spd": {"L": 10, "pwmL": 42, "pwmR": 43}}))
    _, d, _ = store.snapshot()
    assert d["outL"] == [42]      # geen outL -> valt terug op pwmL
    assert d["outR"] == [43]


def test_store_ignores_bad_json():
    store = dashboard.Store(maxlen=5)
    store.add("dit is geen json")
    assert store.count == 0
