#include "./../include/correlation_analyzer.h"
#include "./../include/matched_hit_analyzer.h"
#include "./../include/channel_map.h"
#include "./../include/hit_reader.h"
#include "./../include/hit_extractor.h"
#include "./../include/tracker.h"
#include "./../include/through_event_extractor.h"
#include "./../include/through_event_reader.h"
#include "./../include/alignment_data.h"

#include <vector>
#include <array>
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <nlohmann/json.hpp>

#include <TH2D.h>
#include <TH1D.h>
#include <TF1.h>

TH2D* CorrelationAnalyzer::FrontStripBackStripXCorrelation(){
    TH2D* hist = new TH2D(Form("front_strip_back_strip_x_corr_%p", this), ";Front Strip X[mm];Back Strip X[mm]", 32, -2, 2, 32, -2, 2);

    td_.tree_->Draw(Form("strip_position_back_x:strip_position_front_x>>%s", hist->GetName()), "", "colz");

    return hist;
}

TH2D* CorrelationAnalyzer::FrontStripBackStripYCorrelation(){
    TH2D* hist = new TH2D(Form("front_strip_back_strip_y_corr_%p", this), ";Front Strip Y[mm];Back Strip Y[mm]", 32, -2, 2, 32, -2, 2);

    td_.tree_->Draw(Form("strip_position_back_y:strip_position_front_y>>%s", hist->GetName()), "", "colz");

    return hist;
}

TH2D* CorrelationAnalyzer::FrontStripHitmap(){
    TH2D* hist = new TH2D(Form("front_strip_hitmap_%p", this), ";Front Strip X[mm];Front Strip Y[mm]", 32, -2, 2, 32, -2, 2);

    td_.tree_->Draw(Form("strip_position_front_y:strip_position_front_x>>%s", hist->GetName()), "", "colz");

    return hist;
}

TH2D* CorrelationAnalyzer::BackStripHitmap(){
    TH2D* hist = new TH2D(Form("back_strip_hitmap_%p", this), ";Back Strip X[mm];Back Strip Y[mm]", 32, -2, 2, 32, -2, 2);

    td_.tree_->Draw(Form("strip_position_back_y:strip_position_back_x>>%s", hist->GetName()), "", "colz");

    return hist;
}

TH2D* CorrelationAnalyzer::FrontDutHitmap(){
    AlignmentData alignment_data;
    TH2D* hist = new TH2D(Form("front_dut_hitmap_%p", this), ";Front DUT X[mm];Front DUT Y[mm]", 32, -2, 2, 32, -2, 2);

    td_.tree_->Draw(Form("dut_position_front_y:dut_position_front_x>>%s", hist->GetName()), "", "colz");

    return hist;
}

TH2D* CorrelationAnalyzer::BackDutHitmap(){
    AlignmentData alignment_data;
    TH2D* hist = new TH2D(Form("back_dut_hitmap_%p", this), ";Back DUT X[mm];Back DUT Y[mm]", 32, -2, 2, 32, -2, 2);

    td_.tree_->Draw(Form("dut_position_back_y:dut_position_back_x>>%s", hist->GetName()), "", "colz");

    return hist;
}

TH2D* CorrelationAnalyzer::FrontExtrapolatedTrackHitmap(){
    TH2D* hist = new TH2D(Form("front_extrapolated_track_hitmap_%p", this), ";Extrapolated DUT Position Front X [mm];Extrapolated DUT Position Front Y [mm]", 16, -2, 2, 16, -2, 2);

    td_.tree_->Draw(Form("extrapolated_front_y:extrapolated_front_x>>%s", hist->GetName()), "", "colz");

    return hist;
}

TH2D* CorrelationAnalyzer::BackExtrapolatedTrackHitmap(){
    TH2D* hist = new TH2D(Form("back_extrapolated_track_hitmap_%p", this), ";Extrapolated DUT Position Back X [mm];Extrapolated DUT Position Back Y [mm]", 16, -2, 2, 16, -2, 2);

    td_.tree_->Draw(Form("extrapolated_back_y:extrapolated_back_x>>%s", hist->GetName()), "", "colz");

    return hist;
}

TH2D* CorrelationAnalyzer::FrontStripFrontDutXCorrelation(){
    TH2D* hist = new TH2D(Form("front_strip_front_dut_x_corr_%p", this), ";Front Strip X[mm];Front DUT X[mm]", 32, -2, 2, 32, -2, 2);

    td_.tree_->Draw(Form("dut_position_front_x:strip_position_front_x>>%s", hist->GetName()), "", "colz");

    return hist;
}

TH2D* CorrelationAnalyzer::BackStripBackDutXCorrelation(){
    TH2D* hist = new TH2D(Form("back_strip_back_dut_x_corr_%p", this), ";Back Strip X[mm];Back DUT X[mm]", 32, -2, 2, 32, -2, 2);

    td_.tree_->Draw(Form("dut_position_back_x:strip_position_back_x>>%s", hist->GetName()), "", "colz");

    return hist;
}

TH2D* CorrelationAnalyzer::FrontStripBackDutXCorrelation(){
    TH2D* hist = new TH2D(Form("front_strip_back_dut_x_corr_%p", this), ";Front Strip X[mm];Back DUT X[mm]", 32, -2, 2, 32, -2, 2);

    td_.tree_->Draw(Form("dut_position_back_x:strip_position_front_x>>%s", hist->GetName()), "", "colz");

    return hist;
}

TH2D* CorrelationAnalyzer::BackStripFrontDutXCorrelation(){
    TH2D* hist = new TH2D(Form("back_strip_front_dut_x_corr_%p", this), ";Back Strip X[mm];Front DUT X[mm]", 32, -2, 2, 32, -2, 2);

    td_.tree_->Draw(Form("dut_position_front_x:strip_position_back_x>>%s", hist->GetName()), "", "colz");

    return hist;
}

TH2D* CorrelationAnalyzer::FrontStripFrontDutYCorrelation(){
    TH2D* hist = new TH2D(Form("front_strip_front_dut_y_corr_%p", this), ";Front Strip Y[mm];Front DUT Y[mm]", 32, -2, 2, 32, -2, 2);

    td_.tree_->Draw(Form("dut_position_front_y:strip_position_front_y>>%s", hist->GetName()), "", "colz");

    return hist;
}

TH2D* CorrelationAnalyzer::BackStripBackDutYCorrelation(){
    TH2D* hist = new TH2D(Form("back_strip_back_dut_y_corr_%p", this), ";Back Strip Y[mm];Back DUT Y[mm]", 32, -2, 2, 32, -2, 2);

    td_.tree_->Draw(Form("dut_position_back_y:strip_position_back_y>>%s", hist->GetName()), "", "colz");

    return hist;
}

TH2D* CorrelationAnalyzer::FrontStripBackDutYCorrelation(){
    TH2D* hist = new TH2D(Form("front_strip_back_dut_y_corr_%p", this), ";Front Strip Y[mm];Back DUT Y[mm]", 32, -2, 2, 32, -2, 2);

    td_.tree_->Draw(Form("dut_position_back_y:strip_position_front_y>>%s", hist->GetName()), "", "colz");

    return hist;
}

TH2D* CorrelationAnalyzer::BackStripFrontDutYCorrelation(){
    TH2D* hist = new TH2D(Form("back_strip_front_dut_y_corr_%p", this), ";Back Strip Y[mm];Front DUT Y[mm]", 32, -2, 2, 32, -2, 2);

    td_.tree_->Draw(Form("dut_position_front_y:strip_position_back_y>>%s", hist->GetName()), "", "colz");

    return hist;
}

TH2D* CorrelationAnalyzer::FrontDutPositionExtrapolatedTrackXCorrelation(){
    return DutPositionExtrapolatedTrackCorrelation("front", "x");
}

TH2D* CorrelationAnalyzer::BackDutPositionExtrapolatedTrackXCorrelation(){
    return DutPositionExtrapolatedTrackCorrelation("back", "x");
}

TH2D* CorrelationAnalyzer::FrontDutPositionExtrapolatedTrackYCorrelation(){
    return DutPositionExtrapolatedTrackCorrelation("front", "y");
}

TH2D* CorrelationAnalyzer::BackDutPositionExtrapolatedTrackYCorrelation(){
    return DutPositionExtrapolatedTrackCorrelation("back", "y");
}

TH2D* CorrelationAnalyzer::DutPositionExtrapolatedTrackCorrelation(const char* side, const char* axis){
    const bool centered = td_.strip_reconstruction_condition_ == "Jps2026AlignmentStrip"
        && td_.pixel_reconstruction_condition_ == "Shower2HitJps2026Alignment";
    double offset = 0.0;
    double half_range = 2.0;
    if(centered){
        auto* saved = dynamic_cast<TNamed*>(td_.file_->Get("alignment_constants_mm"));
        if(!saved) throw std::runtime_error("Missing saved JPS2026 alignment constants");
        const auto constants = nlohmann::json::parse(saved->GetTitle());
        if(constants.at("unit") != "mm") throw std::runtime_error("Expected alignment in mm");
        // Aligned coordinate = local coordinate - saved offset.
        offset = constants.at(std::string("dut_") + side).at(axis).get<double>();
        // Use the same symmetric range for all four pads, retaining 0.125 mm bins.
        for(const auto* s : {"front", "back"}){
            for(const auto* a : {"x", "y"}){
                const double value = constants.at(std::string("dut_") + s).at(a).get<double>();
                if(!std::isfinite(value)) throw std::runtime_error("Non-finite alignment offset");
                for(const auto& branch : {std::string("dut_position_") + s + "_" + a,
                                         std::string("extrapolated_") + s + "_" + a}){
                    if(td_.tree_->GetEntries()){
                        half_range = std::max(half_range, std::abs(td_.tree_->GetMinimum(branch.c_str()) + value) + 0.125);
                        half_range = std::max(half_range, std::abs(td_.tree_->GetMaximum(branch.c_str()) + value) + 0.125);
                    }
                }
            }
        }
        half_range = std::ceil(half_range / 0.125) * 0.125;
    }
    const std::string name = Form("%s_dut_position_extrapolated_track_%s_corr_%p", side, axis, this);
    const std::string suffix = centered ? " relative to DUT center [mm]" : " [mm]";
    const std::string title = std::string(";") + "Extrapolated " + side + " " + axis + suffix
        + ";Reconstructed " + side + " " + axis + suffix;
    const int bins = centered ? static_cast<int>(std::lround(2.0 * half_range / 0.125)) : 32;
    auto* hist = new TH2D(name.c_str(), title.c_str(), bins, -half_range, half_range, bins, -half_range, half_range);
    const std::string expression = Form("(dut_position_%s_%s+(%.17g)):(extrapolated_%s_%s+(%.17g))>>%s",
        side, axis, offset, side, axis, offset, name.c_str());
    td_.tree_->Draw(expression.c_str(), "", "goff");
    return hist;
}

TH1D* CorrelationAnalyzer::DifferenceFrontExtrapolatedTrackDutPositionX(){
    TH1D* hist = new TH1D(Form("difference_front_extrapolated_track_dut_position_x_%p", this), ";Reconstructed DUT Position Front X [mm] - Extrapolated DUT Position Front X [mm];Entries", 32, -2, 2);

    td_.tree_->Draw(Form("dut_position_front_x - extrapolated_front_x>>%s", hist->GetName()), "", "");

    hist->Fit("gaus", "", "", -1, 0);

    return hist;
}

TH1D* CorrelationAnalyzer::DifferenceBackExtrapolatedTrackDutPositionX(){
    TH1D* hist = new TH1D(Form("difference_back_extrapolated_track_dut_position_x_%p", this), ";Reconstructed DUT Position Back X [mm] - Extrapolated DUT Position Back X [mm];Entries", 32, -2, 2);

    td_.tree_->Draw(Form("dut_position_back_x - extrapolated_back_x>>%s", hist->GetName()), "", "");

    hist->Fit("gaus", "", "", -0.5, 0.7);

    return hist;
}

TH1D* CorrelationAnalyzer::DifferenceFrontExtrapolatedTrackDutPositionY(){
    TH1D* hist = new TH1D(Form("difference_front_extrapolated_track_dut_position_y_%p", this), ";Reconstructed DUT Position Front Y [mm] - Extrapolated DUT Position Front Y [mm];Entries", 32, -2, 2);

    td_.tree_->Draw(Form("dut_position_front_y - extrapolated_front_y>>%s", hist->GetName()), "", "");

    hist->Fit("gaus", "", "", -1, 0.3);

    return hist;
}

TH1D* CorrelationAnalyzer::DifferenceBackExtrapolatedTrackDutPositionY(){
    TH1D* hist = new TH1D(Form("difference_back_extrapolated_track_dut_position_y_%p", this), ";Reconstructed DUT Position Back Y [mm] - Extrapolated DUT Position Back Y [mm];Entries", 32, -2, 2);

    td_.tree_->Draw(Form("dut_position_back_y - extrapolated_back_y>>%s", hist->GetName()), "", "");

    hist->Fit("gaus", "", "", -1.3, -0.3);

    return hist;
}

TH1D* CorrelationAnalyzer::DifferenceFrontExtrapolatedTrackDutPositionXWithShower(){
    TH1D* hist = new TH1D(Form("difference_front_extrapolated_track_dut_position_x_with_shower_%p", this), ";Reconstructed DUT Position Front X [mm] - Extrapolated DUT Position Front X [mm];Entries", 32, -2, 2);

    td_.tree_->Draw(Form("dut_position_front_x - extrapolated_front_x>>%s", hist->GetName()), "", "");

    hist->Fit("gaus", "", "", 0, 1);

    return hist;
}

TH1D* CorrelationAnalyzer::DifferenceBackExtrapolatedTrackDutPositionXWithShower(){
    TH1D* hist = new TH1D(Form("difference_back_extrapolated_track_dut_position_x_with_shower_%p", this), ";Reconstructed DUT Position Back X [mm] - Extrapolated DUT Position Back X [mm];Entries", 32, -2, 2);

    td_.tree_->Draw(Form("dut_position_back_x - extrapolated_back_x>>%s", hist->GetName()), "", "");

    hist->Fit("gaus", "", "", 0.3, 1.5);

    return hist;
}

TH1D* CorrelationAnalyzer::DifferenceFrontExtrapolatedTrackDutPositionYWithShower(){
    TH1D* hist = new TH1D(Form("difference_front_extrapolated_track_dut_position_y_with_shower_%p", this), ";Reconstructed DUT Position Front Y [mm] - Extrapolated DUT Position Front Y [mm];Entries", 32, -2, 2);

    td_.tree_->Draw(Form("dut_position_front_y - extrapolated_front_y>>%s", hist->GetName()), "", "");

    hist->Fit("gaus", "", "", -1, 0.2);

    return hist;
}

TH1D* CorrelationAnalyzer::DifferenceBackExtrapolatedTrackDutPositionYWithShower(){
    TH1D* hist = new TH1D(Form("difference_back_extrapolated_track_dut_position_y_with_shower_%p", this), ";Reconstructed DUT Position Back Y [mm] - Extrapolated DUT Position Back Y [mm];Entries", 32, -2, 2);

    td_.tree_->Draw(Form("dut_position_back_y - extrapolated_back_y>>%s", hist->GetName()), "", "");

    hist->Fit("gaus", "", "", -0.3, 1);

    return hist;
}
