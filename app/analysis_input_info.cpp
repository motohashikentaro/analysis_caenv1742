#include <TFile.h>
#include <TTree.h>
#include <TNamed.h>
#include <iostream>
#include <iomanip>
#include <memory>
#include <sstream>
#include <string>
#include <cmath>
#include <stdexcept>
#include "../include/feature_reader.h"
#include "../include/hit_reader.h"
#include "../include/matched_hit_analyzer.h"
#include "../include/through_event_reader.h"
#include "../include/tracker.h"

void Require(bool ok, const std::string& message){
    if(!ok) throw std::runtime_error(message);
}

int CheckHit(const char* feature, const char* hit){
    FeatureReader fr(feature);
    HitReader hr(hit);
    auto& fd = fr.GetFeatureData();
    auto& hd = hr.GetHitData();
    Long64_t row = 0;
    for(Long64_t i = 0; i < fd.nentries_; ++i){
        fd.tree_->GetEntry(i);
        const auto& e = fd.ef_;
        const auto t = e.board == 0 ? SelectionConditions::CorrectThresTracker.condition(e)
                                   : SelectionConditions::CorrectThresDut.condition(e);
        if(!t) continue;
        Require(row < hd.nentries_, "Cached hit has too few rows");
        hd.tree_->GetEntry(row++);
        const auto& h = hd.eh_;
        Require(h.evt == e.evt && h.board == e.board && h.ch == e.ch && h.pedestal == e.pedestal
                && h.peak_adc == e.peak_adc && h.peak_time == e.peak_time
                && h.raise_time == e.raise_times[*t] && h.fall_time == e.fall_times[*t]
                && h.charge == e.charges[*t] && h.tot == e.tots[*t] && h.raise_slope == e.raise_slopes[*t],
                "Cached hit does not match current feature/selection at row " + std::to_string(row - 1));
    }
    Require(row == hd.nentries_, "Cached hit has extra rows");
    std::cout << "{\"verified_hit_rows\":" << row << "}\n";
    return 0;
}

int CheckThrough(const char* hit, const char* through){
    HitReader hr(hit);
    ThroughEventReader tr(through);
    auto& hd = hr.GetHitData();
    auto& td = tr.GetThroughEventData();
    const auto* pixel = &ReconstructionConditions::Shower2HitJps2026Alignment;
    if(td.pixel_reconstruction_condition_ == "Seed3x3ChargeJps2026Alignment") pixel = &ReconstructionConditions::Seed3x3ChargeJps2026Alignment;
    else Require(td.pixel_reconstruction_condition_ == pixel->name, "Unknown cached pixel condition");
    Require(td.tree_->GetBranch("total_charge_front") && td.tree_->GetBranch("total_charge_back"), "Cached ROOT lacks total charge");
    td.tree_->SetBranchAddress("total_charge_front", &td.te_.total_charge_front);
    td.tree_->SetBranchAddress("total_charge_back", &td.te_.total_charge_back);
    MatchedHitAnalyzer analyzer(hd, ReconstructionConditions::Jps2026AlignmentStrip, *pixel);
    Tracker tracker;
    Long64_t row = 0;
    auto check = [&](Long64_t evt, const std::vector<EvtHit>& hits){
        const auto p = analyzer.Reconstruct(hits);
        if(!p) return;
        Require(row < td.nentries_, "Cached through-event has too few rows");
        td.tree_->GetEntry(row++);
        const auto t = tracker.Track(*p);
        const auto& a = td.te_;
        Require(a.evt == evt && a.n_hit_ch_front == p->n_hit_ch_front && a.n_hit_ch_back == p->n_hit_ch_back,
                "Cached event ID/count mismatch");
        const std::vector<std::pair<double, double>> values{
            {a.strip_position_front_x,p->strip_position_front_x}, {a.strip_position_front_y,p->strip_position_front_y},
            {a.strip_position_back_x,p->strip_position_back_x}, {a.strip_position_back_y,p->strip_position_back_y},
            {a.dut_position_front_x,p->dut_position_front.x}, {a.dut_position_front_y,p->dut_position_front.y},
            {a.dut_position_back_x,p->dut_position_back.x}, {a.dut_position_back_y,p->dut_position_back.y},
            {a.extrapolated_front_x,t.extrapolated_front_x}, {a.extrapolated_front_y,t.extrapolated_front_y},
            {a.extrapolated_back_x,t.extrapolated_back_x}, {a.extrapolated_back_y,t.extrapolated_back_y},
            {a.slope_x,t.slope_x}, {a.slope_y,t.slope_y},
            {a.total_charge_front,p->total_charge_front}, {a.total_charge_back,p->total_charge_back}};
        for(const auto& v: values) Require(std::isfinite(v.first) && std::abs(v.first-v.second) <= 1e-12*(1+std::abs(v.second)),
                                          "Cached through-event value mismatch at event " + std::to_string(evt));
    };
    std::vector<EvtHit> hits;
    Long64_t evt = -1;
    for(Long64_t i = 0; i < hd.nentries_; ++i){
        hd.tree_->GetEntry(i);
        if(!hits.empty() && evt != hd.eh_.evt){ check(evt,hits); hits.clear(); }
        evt = hd.eh_.evt;
        hits.push_back(hd.eh_);
    }
    if(!hits.empty()) check(evt,hits);
    Require(row == td.nentries_, "Cached through-event has extra rows");
    std::cout << "{\"verified_through_events\":" << row << "}\n";
    return 0;
}

std::string Quote(const std::string& value){
    std::ostringstream out;
    out << '"';
    for(unsigned char c: value){
        if(c == '"' || c == '\\') out << '\\' << c;
        else if(c < 32) out << "\\u" << std::hex << std::setw(4) << std::setfill('0') << static_cast<int>(c);
        else out << c;
    }
    out << '"';
    return out.str();
}

int main(int argc, char* argv[]){
    try{
    if(argc == 4 && std::string(argv[1]) == "--check-hit") return CheckHit(argv[2], argv[3]);
    if(argc == 4 && std::string(argv[1]) == "--check-through") return CheckThrough(argv[2], argv[3]);
    if(argc != 2) return 1;
    std::unique_ptr<TFile> f(TFile::Open(argv[1], "READ"));
    if(!f || f->IsZombie()) return 1;
    auto* tree = dynamic_cast<TTree*>(f->Get("tree"));
    if(!tree) return 1;
    std::cout << "{\"entries\":" << tree->GetEntries();
    for(const char* key: {"run_number", "feature_condition", "tracker_condition", "dut_condition",
                         "strip_reconstruction_condition", "pixel_reconstruction_condition", "alignment_version",
                         "alignment_constants_mm", "source_hit_file", "pixel_reconstruction_definition"}){
        if(auto* v = dynamic_cast<TNamed*>(f->Get(key))) std::cout << ',' << Quote(key) << ':' << Quote(v->GetTitle());
    }
    std::cout << "}\n";
    }catch(const std::exception& error){
        std::cerr << error.what() << '\n';
        return 1;
    }
}
