#!/usr/bin/env python3
"""Integration checks using small ROOT trees with known charge distributions.

Run with the ROOT Python environment:
  python verification/energy_response/check_energy_response.py bin/analysis_energy_resolution
All inputs and outputs are written to a TemporaryDirectory.
"""
import csv
import json
import math
from array import array
from pathlib import Path
import subprocess
import sys
import tempfile

import ROOT

ROOT.gROOT.SetBatch(True)


def read_csv(path):
    with path.open() as stream:
        return list(csv.DictReader(stream))


def close(value, expected):
    assert math.isclose(float(value), expected, rel_tol=1e-10, abs_tol=1e-10), (value, expected)


def make_input(path, run, front, back, tracker="existing_tracker", omit=None):
    file = ROOT.TFile(str(path), "RECREATE")
    tree = ROOT.TTree("tree", "fixture")
    values = {
        "total_charge_front": array("d", [0]),
        "total_charge_back": array("d", [0]),
        "n_hit_ch_front": array("i", [1]),
        "n_hit_ch_back": array("i", [1]),
    }
    for name, value in values.items():
        if name != omit:
            tree.Branch(name, value, name + ("/D" if value.typecode == "d" else "/I"))
    for q_front, q_back in zip(front, back):
        values["total_charge_front"][0] = q_front
        values["total_charge_back"][0] = q_back
        tree.Fill()
    tree.Write()
    for name, title in {
        "run_number": run,
        "feature_condition": "saved_charge",
        "tracker_condition": tracker,
        "dut_condition": "saved_dut_selection",
        "strip_reconstruction_condition": "saved_strip_reconstruction",
        "pixel_reconstruction_condition": "saved_pixel_reconstruction",
    }.items():
        ROOT.TNamed(name, title).Write()
    file.Close()


def main():
    binary = Path(sys.argv[1]).resolve()
    with tempfile.TemporaryDirectory(prefix="energy_response_check_") as temporary:
        directory = Path(temporary)
        inputs = directory / "input"
        inputs.mkdir()
        metadata = directory / "metadata.csv"
        metadata.write_text(
            "run_number,energy,nw,position\n"
            "1,1,2,-1\n2,2,2,-1\n3,2,2,-1\n4,3,2,0\n"
            "5,4,2,-1\n6,1,4,-1\n7,2,4,-1\n8,2,2,-1\n"
        )
        for number, front in [(1, [9, 11, 13, 15]), (2, [19, 21]), (3, [23, 25])]:
            make_input(inputs / f"run_{number}.root", str(number), front, [2*q + 1 for q in front])
        make_input(inputs / "run_4.root", "4", [-2, 0, 2, 4], [0, 0, 0, 0])
        make_input(inputs / "run_5.root", "5", [], [])
        make_input(inputs / "run_6.root", "6", [0], [0])
        make_input(inputs / "run_7.root", "7", [10], [0])
        make_input(inputs / "run_8.root", "8", [100, 102], [20, 22], tracker="different_tracker")
        make_input(inputs / "merged.root", "1-3", [9, 11, 13, 15, 19, 21, 23, 25], [0]*8)
        output = directory / "result"
        command = [str(binary), str(inputs), str(output), str(metadata)]
        result = subprocess.run(command, text=True, capture_output=True)
        assert result.returncode == 0, result.stdout + result.stderr
        rows = read_csv(output / "run_summary.csv")
        first = next(r for r in rows if r["run_number"] == "1" and r["channel"] == "front")
        close(first["mean_charge"], 12)
        close(first["stddev_population"], math.sqrt(5))
        close(first["sample_stddev"], math.sqrt(20/3))
        close(first["mean_stderr"], math.sqrt(5/3))
        close(first["rms_about_zero"], math.sqrt(149))
        close(first["q16"], 9.96)
        close(first["q84"], 14.04)
        summed = next(r for r in rows if r["run_number"] == "1" and r["channel"] == "sum")
        close(summed["mean_charge"], 37)
        close(summed["stddev_population"], math.sqrt(45))  # includes front/back covariance
        condition = first["condition_id"]
        assert all(r["response_included"] == "0" for r in rows if r["run_number"] in {"1-3", "5"})
        zeros = next(r for r in rows if r["run_number"] == "4" and r["channel"] == "front")
        assert zeros["n"] == "4"  # negative and zero charges are retained
        close(zeros["mean_charge"], 1)
        grouped = read_csv(output / "condition_summary.csv")
        pooled = next(r for r in grouped if r["condition_id"] == condition and r["energy_GeV"] == "2" and r["channel"] == "front" and r["position"] == "-1")
        assert pooled["n"] == "4" and pooled["n_runs"] == "2"
        close(pooled["mean_charge"], 22)
        assert any(r["condition_id"] != condition for r in grouped)
        fits = read_csv(output / "response_fits.csv")
        fit = next(r for r in fits if r["family_id"] == condition + "_W2_position_-1" and r["channel"] == "front")
        close(fit["slope_charge_per_GeV"], 10)
        close(fit["intercept_charge"], 2)
        assert fit["n_energy_points"] == "2"
        fallback = next(r for r in fits if r["family_id"] == condition + "_W4_position_-1" and r["channel"] == "front")
        assert fallback["weighting"] == "unweighted_all_points"
        close(fallback["slope_charge_per_GeV"], 10)
        assert math.isnan(float(fallback["slope_error"]))
        points = read_csv(output / "response_points.csv")
        point = next(r for r in points if r["family_id"] == fit["family_id"] and r["energy_GeV"] == "1" and r["channel"] == "front")
        close(point["relative_residual_percent"], 0)
        close(point["calibrated_stddev_over_E"], math.sqrt(5)/10)
        conditions = json.loads((output / "conditions.json").read_text())
        assert conditions["quality_cuts"] == []
        descriptions = json.loads((output / "plot_descriptions.json").read_text())
        described = {p["file"] for p in descriptions["plots"]}
        actual = {str(p.relative_to(output)) for p in output.rglob("*") if p.suffix in {".png", ".pdf"}}
        assert described == actual
        root = ROOT.TFile(str(output / "analysis.root"), "READ")
        for spec in descriptions["plots"]:
            assert spec["x"] and spec["y"] and spec["fill"] and spec["population"]
            canvas = root.Get(spec["root_objects"][0])
            assert canvas, spec
            if "nw" in spec:
                assert spec["nw"] != 0
            if spec["file"].endswith("/response.png"):
                assert not canvas.GetPad(3)
                for panel, channel in enumerate(("front", "back"), 1):
                    pad = canvas.GetPad(panel)
                    frame = pad.GetPrimitive("hframe")
                    assert frame.GetXaxis().GetXmin() == 0.0 and frame.GetMinimum() == 0.0
                    graph = next(obj for obj in pad.GetListOfPrimitives()
                                 if obj.InheritsFrom("TGraphErrors") and obj.GetName().endswith("_first"))
                    for i in range(graph.GetN()):
                        row = next(r for r in grouped if r["condition_id"] == spec["condition_id"]
                                   and int(r["nw"]) == spec["nw"] and float(r["position"]) == spec["position"]
                                   and r["channel"] == channel and float(r["energy_GeV"]) == graph.GetPointX(i))
                        expected = float(row["mean_charge"]) * 9.765625e-16
                        assert math.isclose(graph.GetPointY(i), expected, rel_tol=1e-12, abs_tol=1e-30)
            for item in canvas.GetListOfPrimitives():
                if item.InheritsFrom("TPad"):
                    frame = item.GetPrimitive("hframe")
                    if frame:
                        assert frame.GetXaxis().GetTitle() and frame.GetYaxis().GetTitle(), spec
                        for primitive in item.GetListOfPrimitives():
                            if primitive.InheritsFrom("TLegend"):
                                assert primitive.GetX1NDC() >= item.GetLeftMargin(), spec
        root.Close()
        assert (output / "PLOTS.md").is_file() and (output / "COMPLETE").is_file()
        repeated = subprocess.run(command, text=True, capture_output=True)
        assert repeated.returncode != 0 and "Output is not empty" in repeated.stderr
        for name, omit, q in [("missing", "total_charge_back", 1.0), ("nonfinite", None, math.nan)]:
            bad = directory / (name + ".root")
            make_input(bad, "1", [q], [2], omit=omit)
            result = subprocess.run([str(binary), str(bad), str(directory/name), str(metadata)], text=True, capture_output=True)
            assert result.returncode != 0 and not (directory/name/"COMPLETE").exists()
        print("PASS: numerical statistics, event pooling, condition/position separation, merged runs, zero/negative charges,")
        print("      linear calibration, one-event fallback, plot documentation, ROOT objects and invalid-input handling")


if __name__ == "__main__":
    main()
