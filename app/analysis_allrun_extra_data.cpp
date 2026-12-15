#include "./../include/through_event_reader.h"
#include "./../include/plot_supporter.h"

#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <map>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include <TCanvas.h>
#include <TF1.h>
#include <TFitResult.h>
#include <TFitResultPtr.h>
#include <TH1D.h>
#include <TLatex.h>
#include <TROOT.h>
#include <TStyle.h>
#include <TString.h>
#include <TFile.h>
#include <TPad.h>

namespace fs = std::filesystem;

namespace {

// ヒストグラム・フィットの共通設定
int kHistogramBins = 60; // 0.10 mm bins over [-3, 3] mm
constexpr double kHistogramMin = -3.0;
constexpr double kHistogramMax = 3.0;

double kFitHalfWidth = 0.5;
bool single_input = false;
bool slide_style = false;
std::string condition_identity;
constexpr double kInitialSigma = 0.5;
constexpr double kSigmaMin = 0.01;

struct RunMetadata {
    double energy;
    int nw;
    double position;
};

std::string Trim(const std::string& text)
{
    const auto begin = text.find_first_not_of(" \t\r\n");

    if (begin == std::string::npos) {
        return "";
    }

    const auto end = text.find_last_not_of(" \t\r\n");

    return text.substr(begin, end - begin + 1);
}

// "05088" と "5088" を同じRun番号として扱う。
// "05434-05438" のような複数Run表記は対象外。
int ParseRunNumber(const std::string& text)
{
    const std::string value = Trim(text);

    if (value.empty()
        || value.find_first_not_of("0123456789") != std::string::npos) {
        throw std::runtime_error(
            "Invalid single run number: " + text
        );
    }

    return std::stoi(value);
}

// 数値のみの単純なCSVを想定。
std::vector<std::string> SplitCsv(const std::string& line)
{
    std::vector<std::string> columns;
    std::stringstream stream(line);
    std::string column;

    while (std::getline(stream, column, ',')) {
        columns.push_back(Trim(column));
    }

    return columns;
}

std::map<int, RunMetadata> ReadMetadata(const fs::path& path)
{
    std::ifstream input(path);

    if (!input) {
        throw std::runtime_error(
            "Cannot open metadata: " + path.string()
        );
    }

    std::map<int, RunMetadata> metadata;

    std::string line;
    std::size_t line_number = 0;

    while (std::getline(input, line)) {
        ++line_number;

        // UTF-8 BOM付きCSVにも対応。
        if (line_number == 1
            && line.compare(0, 3, "\xEF\xBB\xBF") == 0) {
            line.erase(0, 3);
        }

        line = Trim(line);

        if (line.empty() || line.front() == '#') {
            continue;
        }

        const auto columns = SplitCsv(line);

        if (!columns.empty() && columns[0] == "run_number") {
            continue;
        }

        if (columns.size() < 4) {
            throw std::runtime_error(
                "Metadata needs 4 columns at line "
                + std::to_string(line_number)
            );
        }

        try {
            const int run = ParseRunNumber(columns[0]);

            const RunMetadata values{
                std::stod(columns[1]),
                std::stoi(columns[2]),
                std::stod(columns[3])
            };

            const bool inserted =
                metadata.emplace(run, values).second;

            if (!inserted) {
                throw std::runtime_error(
                    "Duplicate run number: " + columns[0]
                );
            }
        }
        catch (const std::exception& error) {
            throw std::runtime_error(
                "Metadata line " + std::to_string(line_number)
                + ": " + error.what()
            );
        }
    }

    if (metadata.empty()) {
        throw std::runtime_error(
            "Metadata contains no runs: " + path.string()
        );
    }

    return metadata;
}

std::string CsvQuote(const std::string& text)
{
    std::string quoted = "\"";

    for (const char c : text) {
        if (c == '"') {
            quoted += "\"\"";
        }
        else {
            quoted += c;
        }
    }

    quoted += '"';

    return quoted;
}

// σの上限制約は前の実装を維持。
double GetSigmaMax(
    int run,
    const std::string& side,
    const std::string& axis
)
{
    if (run == 5265 && side == "back" && axis == "x") {
        return 2.0;
    }

    return 1.0;
}

// ROOTファイル1個を解析。
// メタデータ未登録の場合はスキップしてfalseを返す。
bool AnalyzeFile(
    const fs::path& input_path,
    const std::map<int, RunMetadata>& metadata,
    const fs::path& output_dir,
    std::ofstream& result_csv,
    std::size_t file_index
)
{
    const std::string input_name = input_path.string();

    ThroughEventReader reader(input_name.c_str());
    ThroughEventData& td = reader.GetThroughEventData();

    if (!td.tree_) {
        throw std::runtime_error("Input tree is null");
    }

    const std::string identity = td.feature_condition_ + "/" + td.HitCondition() + "/" + td.ReconstructionCondition();
    if(identity != condition_identity) throw std::runtime_error("Mixed reconstruction conditions");
    RunMetadata meta{};
    int run = 0;
    if(td.run_number_.find_first_not_of("0123456789") == std::string::npos){
        run = ParseRunNumber(td.run_number_);
        const auto it = metadata.find(run);
        if(it == metadata.end()){
            std::cerr << "[Skip] Metadata not found: " << td.run_number_ << '\n';
            return false;
        }
        meta = it->second;
    }else if(single_input && td.run_number_ == "05434-05438"){
        meta = metadata.at(5434);
        for(int r = 5435; r <= 5438; ++r){
            const auto& m = metadata.at(r);
            if(m.energy != meta.energy || m.nw != meta.nw || m.position != meta.position)
                throw std::runtime_error("Inconsistent reference run metadata");
        }
        run = 5434;
    }else{
        std::cerr << "[Skip] Combined run: " << td.run_number_ << '\n';
        return false;
    }
    if(!single_input && meta.nw == 0){
        std::cerr << "[Skip] Single reference: " << td.run_number_ << '\n';
        return false;
    }
    const auto run_output = single_input ? output_dir : output_dir / "runs" / ("run_" + td.run_number_);
    fs::create_directories(run_output);
    std::ostringstream fit_text;
    fit_text << std::setprecision(17) << "Run_number = " << td.run_number_
        << "\nFeature_condition = " << td.feature_condition_
        << "\nHit_condition = " << td.HitCondition()
        << "\nStrip_condition = " << td.strip_reconstruction_condition_
        << "\nPixel_condition = " << td.pixel_reconstruction_condition_
        << "\nHistogram_bins = " << kHistogramBins << "\nFit_half_width_mm = " << kFitHalfWidth << "\n\n";

    const std::array<std::string, 2> axes{"x", "y"};
    const std::array<std::string, 2> sides{"front", "back"};

    // ROOTオブジェクト名の重複を防ぐ。
    const std::string tag =
        "file_" + std::to_string(file_index);

    std::array<std::unique_ptr<TH1D>, 4> histograms;
    std::array<std::unique_ptr<TF1>, 4> functions;

    // histograms/functionsより後に宣言し、先に破棄する。
    std::unique_ptr<TCanvas> canvas(
        PlotSupporter::MakeCanvas1D(
            ("canvas_" + tag).c_str(), 2, 2
        )
    );

    // Keep numerical fitting independent of the presentation option.
    if (slide_style) {
        for (int panel = 1; panel <= 4; ++panel) {
            auto* pad = static_cast<TPad*>(canvas->cd(panel));
            const bool right = panel % 2 == 0;
            const bool top = panel <= 2;
            pad->SetPad(right ? 0.51 : 0.0, top ? 0.50 : 0.0,
                        right ? 1.0 : 0.51, top ? 1.0 : 0.50);
            pad->SetLeftMargin(right ? 0.095 : 0.16);
            pad->SetRightMargin(0.025);
            pad->SetBottomMargin(0.16);
            pad->SetTopMargin(0.025);
        }
    }

    std::ostringstream histogram_rows;
    histogram_rows << std::setprecision(17)
        << "side,axis,bin,low_mm,high_mm,count,error\n";

    // 1ファイル分の結果を、解析完了後にまとめて書く。
    std::ostringstream rows;
    rows << std::setprecision(17);

    std::size_t index = 0;

    for (const auto& axis : axes) {
        for (const auto& side : sides) {
            canvas->cd(index + 1);

            const std::string hist_name =
                "hist_" + tag + "_" + side + "_" + axis;

            const std::string fit_name =
                "fit_" + tag + "_" + side + "_" + axis;

            const std::string hist_title =
                ";" + side + " " + axis
                + "_{reco} - " + axis
                + "_{extrapolated} [mm];Entries";

            const std::string expression =
                "dut_position_" + side + "_" + axis
                + " - extrapolated_" + side + "_" + axis;

            // TTree::Drawが名前で見つけられるように登録。
            gROOT->cd();

            histograms[index] = std::make_unique<TH1D>(
                hist_name.c_str(),
                hist_title.c_str(),
                kHistogramBins,
                kHistogramMin,
                kHistogramMax
            );

            TH1D& hist = *histograms[index];
            hist.SetDirectory(gROOT);

            const auto selected = td.tree_->Draw(
                (expression + ">>" + hist_name).c_str(),
                "",
                "goff"
            );

            // 入力ファイルの寿命から切り離す。
            hist.SetDirectory(nullptr);

            if (selected < 0) {
                throw std::runtime_error(
                    "TTree::Draw failed: " + expression
                );
            }

            const double entries = hist.GetEntries();

            const double underflow =
                hist.GetBinContent(0);

            const double overflow =
                hist.GetBinContent(hist.GetNbinsX() + 1);

            const double nan =
                std::numeric_limits<double>::quiet_NaN();

            const double sigma_max =
                GetSigmaMax(run, side, axis);

            double peak_position = nan;
            double fit_min = nan;
            double fit_max = nan;

            double peak = nan;
            double peak_error = nan;

            double mean = nan;
            double mean_error = nan;

            double sigma = nan;
            double sigma_error = nan;

            double chi2 = nan;
            double chi2_ndf = nan;

            int ndf = 0;
            int fit_status = -1;
            int covariance_status = -1;

            bool fit_valid = false;

            if (hist.Integral(1, hist.GetNbinsX()) > 0.0) {
                // Sum three adjacent bins to locate the core peak without fitting the tails.
                int mode = 1;
                double maximum = -1.0;
                for(int b = 1; b <= hist.GetNbinsX(); ++b){
                    double content = 0.0;
                    for(int j = std::max(1, b - 1); j <= std::min(hist.GetNbinsX(), b + 1); ++j)
                        content += hist.GetBinContent(j);
                    if(content > maximum){ maximum = content; mode = b; }
                }
                peak_position = hist.GetBinCenter(mode);

                // Core-only range, identical rule for single and shower.
                fit_min = peak_position - kFitHalfWidth;
                fit_max = peak_position + kFitHalfWidth;

                functions[index] = std::make_unique<TF1>(
                    fit_name.c_str(),
                    "[0]*exp(-0.5*((x-[1])/[2])^2)",
                    fit_min,
                    fit_max
                );

                TF1& fit = *functions[index];

                fit.SetParNames("Peak", "Mean", "#sigma");

                fit.SetParameters(
                    hist.GetMaximum(),
                    peak_position,
                    kInitialSigma
                );

                fit.SetParLimits(
                    2,
                    kSigmaMin,
                    sigma_max
                );

                // R: TF1で指定した範囲
                // S: 詳細なフィット結果を取得
                // Q: フィットログを抑制
                // N: 関数をヒストグラムに保存・描画しない
                TFitResultPtr result =
                    hist.Fit(&fit, "RSQN");

                fit_status = static_cast<int>(result);

                if (result.Get()) {
                    fit_valid = result->IsValid();

                    covariance_status =
                        result->CovMatrixStatus();

                    peak = fit.GetParameter(0);
                    peak_error = fit.GetParError(0);

                    mean = fit.GetParameter(1);
                    mean_error = fit.GetParError(1);

                    sigma = fit.GetParameter(2);
                    sigma_error = fit.GetParError(2);

                    chi2 = fit.GetChisquare();
                    ndf = fit.GetNDF();

                    if (ndf > 0) {
                        chi2_ndf =
                            chi2 / static_cast<double>(ndf);
                    }
                }
            }

            PlotSupporter::SetHistStyle1D(&hist);

            if (slide_style) {
                auto* x = hist.GetXaxis();
                auto* y = hist.GetYaxis();
                const std::string side_label = side == "front" ? "Front" : "Back";
                const std::string axis_label = axis == "x" ? "X" : "Y";
                x->SetTitle((side_label + " " + axis_label + " residual [mm]").c_str());
                y->SetTitle(side == "front" ? "Entries" : "");
                x->SetTitleSize(0.055);
                y->SetTitleSize(0.055);
                x->SetLabelSize(0.05);
                y->SetLabelSize(0.05);
                x->SetTitleOffset(1.2);
                y->SetTitleOffset(1.35);
                x->SetNdivisions(506);
                y->SetNdivisions(505);
                // Four large annotation lines stay above the histogram.
                hist.SetMaximum(1.7 * std::max(hist.GetMaximum(), peak > 0 ? peak : 0.0));
                hist.SetMinimum(0);
                for (int bin = 0; bin <= hist.GetNbinsX() + 1; ++bin) {
                    histogram_rows << side << ',' << axis << ',' << bin << ','
                        << x->GetBinLowEdge(bin) << ',' << x->GetBinUpEdge(bin) << ','
                        << hist.GetBinContent(bin) << ',' << hist.GetBinError(bin) << '\n';
                }
            }

            hist.Draw("HIST");

            if (functions[index]) {
                functions[index]->Draw("SAME");
            }

            TLatex latex;
            latex.SetNDC();
            latex.SetTextSize(0.035);

            if (slide_style) {
                latex.SetTextSize(0.047);
                const double left = gPad->GetLeftMargin() + 0.025;
                latex.DrawLatex(left, 0.90, "Work in Progress");
                latex.DrawLatex(left, 0.83, Form("Run %s", td.run_number_.c_str()));
                latex.DrawLatex(left, 0.76, Form("Energy: %.1f GeV", meta.energy));
                latex.DrawLatex(left, 0.69, Form("W plate: %d", meta.nw));
            }
            else {

            latex.DrawLatex(
                0.15, 0.89,
                "Work in Progress"
            );

            latex.DrawLatex(
                0.15, 0.84,
                Form("Run %s", td.run_number_.c_str())
            );

            latex.DrawLatex(
                0.15, 0.79,
                Form("Energy: %.1f GeV", meta.energy)
            );

            latex.DrawLatex(
                0.15, 0.74,
                Form("W plate: %d", meta.nw)
            );

            // positionの単位はメタデータの定義に従う。
            latex.DrawLatex(
                0.15, 0.69,
                Form("Position: %.2f", meta.position)
            );

            if (fit_valid && fit_status == 0) {
                latex.DrawLatex(
                    0.15, 0.64,
                    Form(
                        "#mu = %.3f #pm %.3f mm",
                        mean,
                        mean_error
                    )
                );

                latex.DrawLatex(
                    0.15, 0.59,
                    Form(
                        "#sigma = %.3f #pm %.3f mm",
                        sigma,
                        sigma_error
                    )
                );
            }
            else {
                latex.DrawLatex(
                    0.15, 0.64,
                    "Fit failed / no data"
                );
            }

            }

            rows
                << td.run_number_ << ','
                << meta.energy << ','
                << meta.nw << ','
                << meta.position << ','
                << side << ','
                << axis << ','
                << entries << ','
                << underflow << ','
                << overflow << ','
                << peak_position << ','
                << fit_min << ','
                << fit_max << ','
                << kSigmaMin << ','
                << sigma_max << ','
                << peak << ','
                << peak_error << ','
                << mean << ','
                << mean_error << ','
                << sigma << ','
                << sigma_error << ','
                << chi2 << ','
                << ndf << ','
                << chi2_ndf << ','
                << fit_status << ','
                << (fit_valid ? 1 : 0) << ','
                << covariance_status << ','
                << kHistogramBins << ',' << kFitHalfWidth << ','
                << ((sigma >= sigma_max * 0.9999 || sigma <= kSigmaMin * 1.0001) ? 1 : 0) << ','
                << CsvQuote(input_path.string())
                << '\n';

            fit_text << "[" << side << "_" << axis << "]\n"
                << "Mean_single = " << mean << " +/- " << mean_error << " mm\n"
                << "Sigma_single = " << sigma << " +/- " << sigma_error << " mm\n"
                << "Fit_status = " << fit_status << "\nFit_valid = " << (fit_valid ? "true" : "false")
                << "\nCovMatrix_status = " << covariance_status
                << "\nFit_min_mm = " << fit_min << "\nFit_max_mm = " << fit_max << "\n\n";
            ++index;
        }
    }

    const fs::path image_path = run_output / "difference.png";
    std::ofstream text_output(run_output / "fit_results.txt");
    text_output << fit_text.str();
    text_output.close();
    if(!text_output) throw std::runtime_error("Cannot write fit text");

    canvas->SaveAs(image_path.string().c_str());
    if (slide_style) {
        canvas->SaveAs((run_output / "difference.pdf").string().c_str());
        std::ofstream histogram_csv(run_output / "histogram_bins.csv");
        histogram_csv << histogram_rows.str();
        histogram_csv.close();
        if (!histogram_csv) throw std::runtime_error("Cannot write histogram CSV");
        TFile saved((run_output / "difference.root").string().c_str(), "CREATE");
        if (saved.IsZombie()) throw std::runtime_error("Cannot create saved plot ROOT");
        canvas->Write("difference");
        for (std::size_t i = 0; i < histograms.size(); ++i) {
            histograms[i]->Write();
            if (functions[i]) functions[i]->Write();
        }
        saved.Close();
    }
    canvas->Clear();

    result_csv << rows.str();
    result_csv.flush();

    if (!result_csv) {
        throw std::runtime_error(
            "Failed to write result CSV"
        );
    }

    return true;
}

fs::path RunMetadataPath(const fs::path& project)
{
    const fs::path canonical = project / "config" / "run_metadata.csv";
    return fs::is_regular_file(canonical) ? canonical : project / "data" / "run_metadata.csv";
}

fs::path FindProjectDirectory()
{
    fs::path directory = fs::current_path();

    while (true) {
        const bool has_app =
            fs::is_directory(directory / "app");

        const bool has_metadata = fs::is_regular_file(RunMetadataPath(directory));

        if (has_app && has_metadata) {
            return directory;
        }

        const fs::path parent = directory.parent_path();

        if (parent == directory) {
            break;
        }

        directory = parent;
    }

    throw std::runtime_error(
        "Project directory not found. "
        "Run inside the project containing "
        "app/ and config/run_metadata.csv (or legacy data/run_metadata.csv)."
    );
}

} // namespace

int main(int argc, char* argv[])
{
    if (argc < 2) {
        std::cerr
            << "Usage: " << argv[0]
            << " input.root_or_directory [output_directory] [--fit-half-width mm] [--bins N] [--slide-style]\n"
            << "Relative input paths are resolved "
            << "from the project root.\n";

        return 1;
    }

    try {
        const fs::path project_dir =
            FindProjectDirectory();

        // 相対パスは、実行位置によらずプロジェクトルート基準。
        // 絶対パスも指定可能。
        const fs::path input_argument = argv[1];

        const fs::path input_dir =
            input_argument.is_absolute()
                ? input_argument
                : project_dir / input_argument;

        const fs::path metadata_path = RunMetadataPath(project_dir);

        fs::path output_argument;
        for(int i = 2; i < argc; ++i){
            const std::string arg = argv[i];
            if(arg == "--fit-half-width" && i + 1 < argc) kFitHalfWidth = std::stod(argv[++i]);
            else if(arg == "--bins" && i + 1 < argc) kHistogramBins = std::stoi(argv[++i]);
            else if(arg == "--slide-style") slide_style = true;
            else if(arg.rfind("--", 0) == 0 || !output_argument.empty()) throw std::runtime_error("Unknown/duplicate argument: " + arg);
            else output_argument = arg;
        }
        if(!std::isfinite(kFitHalfWidth) || kFitHalfWidth <= 0 || kFitHalfWidth > 1.5
           || kHistogramBins < 32 || kHistogramBins > 1200
           || 2 * kFitHalfWidth / ((kHistogramMax - kHistogramMin) / kHistogramBins) < 5)
            throw std::runtime_error("Invalid fit range/binning; require at least five bins in the fit window");
        const auto metadata = ReadMetadata(metadata_path);
        std::vector<fs::path> input_files;
        single_input = fs::is_regular_file(input_dir);
        if(single_input) input_files.push_back(input_dir);
        else if(fs::is_directory(input_dir)){
            for(const auto& entry: fs::directory_iterator(input_dir))
                if(entry.is_regular_file() && entry.path().extension() == ".root") input_files.push_back(entry.path());
        }else throw std::runtime_error("Input not found: " + input_dir.string());

        std::sort(
            input_files.begin(),
            input_files.end()
        );

        if (input_files.empty()) {
            throw std::runtime_error(
                "No ROOT files found directly in: "
                + input_dir.string()
            );
        }

        ThroughEventReader context_reader(input_files.front().c_str());
        const auto& context = context_reader.GetThroughEventData();
        condition_identity = context.feature_condition_ + "/" + context.HitCondition() + "/" + context.ReconstructionCondition();
        std::ostringstream half_width;
        half_width << kFitHalfWidth;
        auto half_tag = half_width.str();
        std::replace(half_tag.begin(), half_tag.end(), '.', 'p');
        const std::string fit_key = "core_h" + half_tag + "_b" + std::to_string(kHistogramBins);
        const fs::path default_dir = single_input
            ? PlotSupporter(context).MakeSaveDir() / "difference" / fit_key
            : project_dir / "result/all_runs/through_event" / condition_identity / "position_resolution/difference" / fit_key;
        const fs::path output_dir = output_argument.empty() ? default_dir
            : (output_argument.is_absolute() ? output_argument : project_dir / output_argument);
        if(fs::exists(output_dir / "fit_results.csv")) throw std::runtime_error("Output already exists: " + output_dir.string());

        fs::create_directories(output_dir);

        const fs::path result_path =
            output_dir / "fit_results.csv";

        std::ofstream result_csv(result_path);

        if (!result_csv) {
            throw std::runtime_error(
                "Cannot open result CSV: "
                + result_path.string()
            );
        }

        result_csv
            << "run_number,energy,nw,position,side,axis,"
            << "entries,underflow,overflow,"
            << "peak_bin_center_mm,"
            << "fit_min_mm,fit_max_mm,"
            << "sigma_min_mm,sigma_max_mm,"
            << "peak,peak_err,"
            << "mean_mm,mean_err_mm,"
            << "sigma_mm,sigma_err_mm,"
            << "chi2,ndf,chi2_ndf,"
            << "fit_status,fit_valid,cov_matrix_status,"
            << "histogram_bins,fit_half_width_mm,fit_at_limit,input_file\n";

        std::ofstream settings(output_dir / "fit_settings.txt");
        settings << "histogram_bins=" << kHistogramBins << "\nfit_half_width_mm=" << kFitHalfWidth
                 << "\nslide_style=" << (slide_style ? "true" : "false")
                 << "\npeak=maximum sum of three adjacent bins\ncondition=" << condition_identity << "\n";
        settings.close();
        if(!settings) throw std::runtime_error("Cannot record fit settings");
        gROOT->SetBatch(true);
        gStyle->SetOptStat(0);
        gStyle->SetOptFit(0);

        std::cout
            << "Project : " << project_dir << '\n'
            << "Input   : " << input_dir << '\n'
            << "Metadata: " << metadata_path << '\n'
            << "Output  : " << output_dir << '\n';

        std::size_t processed = 0;
        std::size_t skipped = 0;
        std::size_t failed = 0;

        for (std::size_t i = 0; i < input_files.size(); ++i) {
            std::cout
                << "[" << i + 1
                << "/" << input_files.size() << "] "
                << input_files[i].filename() << '\n';

            try {
                if (AnalyzeFile(
                    input_files[i],
                    metadata,
                    output_dir,
                    result_csv,
                    i
                )) {
                    ++processed;
                }
                else {
                    ++skipped;
                }
            }
            catch (const std::exception& error) {
                if (!result_csv) {
                    throw;
                }

                std::cerr
                    << "[Error] " << input_files[i]
                    << ": " << error.what() << '\n';

                ++failed;
            }
        }

        result_csv.close();

        if (!result_csv) {
            throw std::runtime_error(
                "Failed to close result CSV"
            );
        }

        std::cout
            << "\nFinished: "
            << processed << " processed, "
            << skipped << " skipped, "
            << failed << " failed\n"
            << "Results: " << result_path << '\n';

        return failed == 0 ? 0 : 1;
    }
    catch (const std::exception& error) {
        std::cerr
            << "[Error] " << error.what() << '\n';

        return 1;
    }
}
