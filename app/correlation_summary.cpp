#include "./../include/correlation_analyzer.h"
#include "./../include/matched_hit_analyzer.h"
#include "./../include/hit_reader.h"
#include "./../include/plot_supporter.h"

#include <array>
#include <iostream>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <nlohmann/json.hpp>

#include <TCanvas.h>
#include <TH1D.h>
#include <TH2D.h>
#include <TLatex.h>
#include <TStyle.h>
#include <TColor.h>
#include <TF1.h>
#include <TLine.h>

int DrawCenteredDutCorrelation(ThroughEventData& td){
    if(td.strip_reconstruction_condition_ != "Jps2026AlignmentStrip"
       || td.pixel_reconstruction_condition_ != "Shower2HitJps2026Alignment"){
        throw std::runtime_error("--dut-correlation-only requires the JPS2026 conditions");
    }
    PlotSupporter ps(td);
    const auto directory = ps.MakeSaveDir();
    const std::string basename = "dut_extrapolated_track_correlation";
    for(const auto& name : {basename + ".png", basename + ".pdf", basename + ".root", std::string("PLOTS.md"),
                           std::string("conditions.json"), std::string("plot_descriptions.json")}){
        if(std::filesystem::exists(directory / name)) throw std::runtime_error("Output already exists: " + (directory / name).string());
    }
    CorrelationAnalyzer ca(td);
    std::array<std::unique_ptr<TH2D>, 4> histograms = {
        std::unique_ptr<TH2D>(ca.FrontDutPositionExtrapolatedTrackXCorrelation()),
        std::unique_ptr<TH2D>(ca.BackDutPositionExtrapolatedTrackXCorrelation()),
        std::unique_ptr<TH2D>(ca.FrontDutPositionExtrapolatedTrackYCorrelation()),
        std::unique_ptr<TH2D>(ca.BackDutPositionExtrapolatedTrackYCorrelation())
    };
    std::array<TLine, 4> diagonals;
    std::unique_ptr<TCanvas> canvas(PlotSupporter::MakeCanvas2D("dut_correlation_centered", 2, 2));
    gStyle->SetOptStat(0);
    nlohmann::json panels = nlohmann::json::array();
    for(std::size_t i=0; i<histograms.size(); ++i){
        auto& hist = *histograms[i];
        hist.SetDirectory(nullptr);
        canvas->cd(i+1);
        PlotSupporter::SetHistStyle2D(&hist);
        hist.GetXaxis()->SetTitleSize(0.035);
        hist.GetYaxis()->SetTitleSize(0.035);
        hist.Draw("COLZ");
        const double half = hist.GetXaxis()->GetXmax();
        diagonals[i].SetX1(-half); diagonals[i].SetY1(-half);
        diagonals[i].SetX2(half); diagonals[i].SetY2(half);
        diagonals[i].SetLineStyle(2);
        diagonals[i].Draw();
        panels.push_back({{"pad", i+1}, {"histogram", hist.GetName()},
            {"entries", hist.GetEntries()}, {"visible_entries", hist.Integral()}, {"half_range_mm", half}});
    }
    canvas->Modified(); canvas->Update();
    TFile output((directory / (basename + ".root")).c_str(), "CREATE");
    if(output.IsZombie()) throw std::runtime_error("Cannot create output ROOT");
    for(const auto& hist : histograms) hist->Write();
    canvas->Write();
    output.Close();
    for(const auto* extension : {".png", ".pdf"}) canvas->SaveAs((directory / (basename + extension)).c_str());
    const auto* saved = dynamic_cast<TNamed*>(td.file_->Get("alignment_constants_mm"));
    const auto constants = nlohmann::json::parse(saved->GetTitle());
    nlohmann::json conditions = {{"input_file", td.file_->GetName()}, {"run_number", td.run_number_},
        {"strip_condition", td.strip_reconstruction_condition_}, {"pixel_condition", td.pixel_reconstruction_condition_},
        {"alignment_constants_mm", constants}, {"display_transform", "u_centered = u_saved + dut_offset; applied to both axes"},
        {"event_selection", "all stored entries; no additional cuts"}, {"bin_width_mm", 0.125}, {"panels", panels}};
    std::ofstream(directory / "conditions.json") << conditions.dump(2) << '\n';
    nlohmann::json descriptions = {{"conditions_file", "conditions.json"}, {"plots", nlohmann::json::array()}};
    for(const auto* extension : {".png", ".pdf"}){
        descriptions["plots"].push_back({{"file", basename + extension},
            {"title", "DUT中心基準の外挿位置と再構成位置の相関"},
            {"x", "外挿位置 − 補正後DUT中心 [mm]"}, {"y", "再構成位置 − 補正後DUT中心 [mm]"},
            {"operation", "TH2.Fill(extrapolated + saved_offset, reconstructed + saved_offset, 1)"},
            {"population", "保存済み全イベント。追加カットなし。"}, {"color", "各ビンのイベント件数。規格化なし。"},
            {"reference", "破線はy=x。両軸に同じ平行移動を加えるためdifferenceは不変。"},
            {"range", "全pad共通の原点対称範囲。全保存値が入るよう拡張。0.125 mm/bin。"},
            {"panels", panels}, {"sources", {basename + ".root", "conditions.json"}}});
    }
    std::ofstream(directory / "plot_descriptions.json") << descriptions.dump(2) << '\n';
    std::ofstream guide(directory / "PLOTS.md");
    guide << "# DUT中心基準の位置相関\n\n"
          << "[PNG](" << basename << ".png) / [PDF](" << basename << ".pdf) / [ROOT](" << basename << ".root)\n\n"
          << "上段：Front X、Back X。下段：Front Y、Back Y。横軸は外挿位置、縦軸は再構成位置 [mm]。\n\n"
          << "両軸とも、ROOTに記録された補正後DUT中心を引いた座標。中心はFront (1.69, 2.66)、Back (1.70, 2.74) mm。\n"
          << "イベント分布の平均を0へ移す処理ではない。保存座標やアライメントは変更せず、differenceも不変。\n\n"
          << "1回のFillは1保存イベント、重み1。色はビンの生のイベント数。追加の位置・品質カットは適用しない。\n"
          << "破線はy=x。全padで同じ原点対称範囲、ビン幅0.125 mm。範囲は全データを含むよう決める。\n"
          << "相関から中央領域を選ぶ処理はまだ実施していない。誤差棒なし、空ビンは0。\n\n"
          << "実行条件・件数・ROOTオブジェクト名は[conditions.json](conditions.json)を参照。\n";
    canvas->Clear();
    std::cout << "Centered DUT correlation: " << directory << '\n';
    return 0;
}

int main(int argc, char** argv){

    if(argc < 2 || argc > 3 || (argc == 3 && std::string(argv[2]) != "--dut-correlation-only")){
        std::cerr << "Usage: " << argv[0] << " through_event.root [--dut-correlation-only]\n";
        return 1;
    }

    ThroughEventReader tr(argv[1]);
    if(argc == 3){
        try{return DrawCenteredDutCorrelation(tr.GetThroughEventData());}
        catch(const std::exception& error){std::cerr << "[Error] " << error.what() << '\n'; return 1;}
    }
    CorrelationAnalyzer ca(tr.GetThroughEventData());

    TH2D* hist1 = ca.FrontStripBackStripXCorrelation();
    TH2D* hist2 = ca.FrontStripBackStripYCorrelation();
    TH2D* hist3 = ca.FrontStripHitmap();
    TH2D* hist4 = ca.BackStripHitmap();
    TH2D* hist5 = ca.FrontDutHitmap();
    TH2D* hist6 = ca.BackDutHitmap();
    TH2D* hist7 = ca.FrontStripFrontDutXCorrelation();
    TH2D* hist8 = ca.FrontStripBackDutXCorrelation();
    TH2D* hist9 = ca.BackStripFrontDutXCorrelation();
    TH2D* hist10 = ca.BackStripBackDutXCorrelation();
    TH2D* hist11 = ca.FrontStripFrontDutYCorrelation();
    TH2D* hist12 = ca.FrontStripBackDutYCorrelation();
    TH2D* hist13 = ca.BackStripFrontDutYCorrelation();
    TH2D* hist14 = ca.BackStripBackDutYCorrelation();
    TH2D* hist19 = ca.FrontExtrapolatedTrackHitmap();
    TH2D* hist20 = ca.BackExtrapolatedTrackHitmap();
    TH2D* hist21 = ca.FrontDutPositionExtrapolatedTrackXCorrelation();
    TH2D* hist22 = ca.BackDutPositionExtrapolatedTrackXCorrelation();
    TH2D* hist23 = ca.FrontDutPositionExtrapolatedTrackYCorrelation();
    TH2D* hist24 = ca.BackDutPositionExtrapolatedTrackYCorrelation();
    TH1D* hist25 = ca.DifferenceFrontExtrapolatedTrackDutPositionX();
    TH1D* hist26 = ca.DifferenceBackExtrapolatedTrackDutPositionX();
    TH1D* hist27 = ca.DifferenceFrontExtrapolatedTrackDutPositionY();
    TH1D* hist28 = ca.DifferenceBackExtrapolatedTrackDutPositionY();

    gStyle->SetOptStat(0);
    auto pramary_color = TColor::GetColor("#008899");
    TLatex* latex = new TLatex();
    latex->SetNDC();

    PlotSupporter ps(tr.GetThroughEventData());
    std::filesystem::path save_dir = ps.MakeSaveDir();

    // 2D histogram
    auto* canvas1 = PlotSupporter::MakeCanvas2D("canvas1", 2, 1);
    std::array<TH2D*, 2> hist_array1 = {hist1, hist2};
    for(int i=0; i<2; ++i){
        canvas1->cd(i+1);
        PlotSupporter::SetHistStyle2D(hist_array1[i]);
        hist_array1[i]->Draw("COLZ");
    }

    auto* canvas2 = PlotSupporter::MakeCanvas2D("canvas2", 2, 2);
    std::array<TH2D*, 4> hist_array2 = {hist3, hist4, hist5, hist6};
    for(int i=0; i<4; ++i){
        canvas2->cd(i+1);
        PlotSupporter::SetHistStyle2D(hist_array2[i]);
        hist_array2[i]->Draw("COLZ");
    }

    auto* canvas3 = PlotSupporter::MakeCanvas2D("canvas3", 2, 2);
    std::array<TH2D*, 4> hist_array3 = {hist7, hist8, hist9, hist10};
    for(int i=0; i<4; ++i){
        canvas3->cd(i+1);
        PlotSupporter::SetHistStyle2D(hist_array3[i]);
        hist_array3[i]->Draw("COLZ");
    }

    auto* canvas4 = PlotSupporter::MakeCanvas2D("canvas4", 2, 2);
    std::array<TH2D*, 4> hist_array4 = {hist11, hist12, hist13, hist14};
    for(int i=0; i<4; ++i){
        canvas4->cd(i+1);
        PlotSupporter::SetHistStyle2D(hist_array4[i]);
        hist_array4[i]->Draw("COLZ");
    }

    auto* canvas6 = PlotSupporter::MakeCanvas2D("canvas6", 2, 1);
    std::array<TH2D*, 2> hist_array6 = {hist19, hist20};
    for(int i=0; i<2; ++i){
        canvas6->cd(i+1);
        PlotSupporter::SetHistStyle2D(hist_array6[i]);
        hist_array6[i]->Draw("COLZ");
    }

    auto* canvas7 = PlotSupporter::MakeCanvas2D("canvas7", 2, 2);
    std::array<TH2D*, 4> hist_array7 = {hist21, hist22, hist23, hist24};
    for(int i=0; i<4; ++i){
        canvas7->cd(i+1);
        PlotSupporter::SetHistStyle2D(hist_array7[i]);
        hist_array7[i]->Draw("COLZ");
    }

    auto* canvas8 = PlotSupporter::MakeCanvas1D("canvas8", 2, 2);
    std::array<TH1D*, 4> hist_array8 = {hist25, hist26, hist27, hist28};

    std::array<std::pair<double, double>, 4> fit_ranges = {{
        {-1.5,  -0.8},   // hist25
        {-1,  0},   // hist26
        {-1.3,  -0.7},   // hist27
        {-1.8,  -1.1}    // hist28
    }};

    for(int i=0; i<4; ++i){
        canvas8->cd(i+1);

        PlotSupporter::SetHistStyle1D(hist_array8[i]);

        const auto [xmin, xmax] = fit_ranges[i];

        hist_array8[i]->Fit("gaus", "0Q", "", xmin, xmax);
        hist_array8[i]->Draw("HIST");

        TF1* fit = hist_array8[i]->GetFunction("gaus");

        if(fit){
            const double mean = fit->GetParameter(1);
            const double sigma = fit->GetParameter(2);

            fit->Draw("SAME");

            latex->DrawLatexNDC(0.6, 0.8, Form("#mu = %.3f", mean));
            latex->DrawLatexNDC(0.6, 0.7, Form("#sigma = %.3f", sigma));

            std::cout
                << hist_array8[i]->GetName()
                << " mean: " << mean
                << ", sigma: " << sigma
                << std::endl;
        }
    }

    TFile* output_file = new TFile((save_dir / "correlation_summary.root").c_str(), "RECREATE");
    output_file->cd();
    hist21->Write();
    hist22->Write();
    hist23->Write();
    hist24->Write();
    hist25->Write();
    hist26->Write();
    hist27->Write();
    hist28->Write();
    output_file->Close();

    canvas1->SaveAs((save_dir / "strip_correlation.png").c_str());
    canvas2->SaveAs((save_dir / "strip_dut_hitmap.png").c_str());
    canvas3->SaveAs((save_dir / "strip_dut_xcorrelation.png").c_str());
    canvas4->SaveAs((save_dir / "strip_dut_ycorrelation.png").c_str());
    canvas6->SaveAs((save_dir / "extrapolated_track_hitmap.png").c_str());
    canvas7->SaveAs((save_dir / "dut_extrapolated_track_correlation.png").c_str());
    canvas8->SaveAs((save_dir / "difference_extrapolated_track_dut_position.png").c_str());
    return 0;
}
