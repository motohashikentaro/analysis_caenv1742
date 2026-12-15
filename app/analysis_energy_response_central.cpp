// Central-region variant of analysis_energy_resolution.cpp; the uncut program is unchanged.
#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <map>
#include <memory>
#include <numeric>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <tuple>
#include <vector>

#include <nlohmann/json.hpp>
#include <TCanvas.h>
#include <TFile.h>
#include <TF1.h>
#include <TGraph.h>
#include <TGraphErrors.h>
#include <TH1D.h>
#include <TH2D.h>
#include <TLatex.h>
#include <TLeaf.h>
#include <TLegend.h>
#include <TLine.h>
#include <TNamed.h>
#include <TROOT.h>
#include <TStyle.h>
#include <TTree.h>
#include "../include/energy_response_plot_options.h"

namespace fs = std::filesystem;
using Json = nlohmann::json;

namespace {

energy_response::PlotOptions plot_options;
constexpr int kBins = 80;
constexpr double kNan = std::numeric_limits<double>::quiet_NaN();
const std::array<std::string, 3> kChannels = {"front", "back", "sum"};
const std::array<std::string, 5> kConditionNames = {
    "feature_condition", "tracker_condition", "dut_condition",
    "strip_reconstruction_condition", "pixel_reconstruction_condition"
};

struct Setting {
    double energy;
    int nw;
    double position;
};

struct Event {
    double front;
    double back;
    int n_front;
    int n_back;

    double Charge(std::size_t channel) const
    {
        if(channel == 0) return front;
        if(channel == 1) return back;
        return front + back;
    }
};

struct Statistics {
    std::size_t n = 0;
    double mean = kNan;
    double stddev = kNan; // population standard deviation, denominator N
    double sample_stddev = kNan; // denominator N-1
    double stderr = kNan;
    double rms_zero = kNan;
    double median = kNan;
    double q16 = kNan;
    double q84 = kNan;
    double minimum = kNan;
    double maximum = kNan;

    double Half68() const {return (q84 - q16) / 2.0;}
};

struct Run {
    fs::path input;
    std::string number;
    std::string condition;
    std::optional<Setting> setting;
    std::string response_note;
    Json metadata;
    std::vector<Event> events;
    Long64_t input_entries = 0;
};

struct Group {
    std::string condition;
    Setting setting;
    std::vector<const Run*> runs;
    std::vector<const Event*> events;
    std::array<Statistics, 3> stats;
};

struct LinearFit {
    bool valid = false;
    std::string status = "insufficient_energy_points";
    std::string weighting = "none";
    std::size_t n = 0;
    double slope = kNan;
    double intercept = kNan;
    double slope_error = kNan;
    double intercept_error = kNan;
    double covariance = kNan;
    double objective = kNan;
    int ndf = 0;
};

std::string Number(double value)
{
    if(!std::isfinite(value)) return "nan";
    std::ostringstream text;
    text << std::setprecision(17) << value;
    return text.str();
}

std::string Quote(const std::string& value)
{
    std::string escaped = "\"";
    for(char c : value){
        if(c == '"') escaped += '"';
        escaped += c;
    }
    return escaped + '"';
}

std::string Trim(std::string value)
{
    const auto begin = value.find_first_not_of(" \t\r\n");
    if(begin == std::string::npos) return "";
    return value.substr(begin, value.find_last_not_of(" \t\r\n") - begin + 1);
}

bool IsSingleRun(const std::string& value)
{
    return !value.empty() && value.find_first_not_of("0123456789") == std::string::npos;
}

std::string SafeName(std::string value)
{
    for(char& c : value){
        if(!std::isalnum(static_cast<unsigned char>(c)) && c != '-' && c != '_') c = '_';
    }
    return value;
}

std::ofstream OpenText(const fs::path& path)
{
    std::ofstream stream(path);
    stream.exceptions(std::ios::badbit | std::ios::failbit);
    return stream;
}

void WriteJson(const fs::path& path, const Json& value)
{
    auto stream = OpenText(path);
    stream << value.dump(2) << '\n';
}

fs::path FindMetadata(const fs::path& input)
{
    for(auto start : {fs::current_path(), fs::absolute(input).parent_path()}){
        while(!start.empty()){
            const auto candidate = start / "data/run_metadata.csv";
            if(fs::is_regular_file(candidate)) return fs::canonical(candidate);
            const auto parent = start.parent_path();
            if(parent == start) break;
            start = parent;
        }
    }
    throw std::runtime_error("run_metadata.csv not found; supply the third argument");
}

std::map<int, Setting> ReadMetadata(const fs::path& path)
{
    std::ifstream stream(path);
    if(!stream) throw std::runtime_error("Cannot open metadata: " + path.string());
    std::map<int, Setting> settings;
    std::string line;
    std::getline(stream, line);
    if(line.compare(0, 3, "\xEF\xBB\xBF") == 0) line.erase(0, 3);
    if(Trim(line) != "run_number,energy,nw,position"){
        throw std::runtime_error("Expected metadata header: run_number,energy,nw,position");
    }
    while(std::getline(stream, line)){
        if(Trim(line).empty()) continue;
        std::stringstream row(line);
        std::array<std::string, 4> values;
        for(auto& value : values){
            if(!std::getline(row, value, ',')) throw std::runtime_error("Invalid metadata row: " + line);
            value = Trim(value);
        }
        if(!IsSingleRun(values[0])) throw std::runtime_error("Invalid metadata run: " + line);
        const int run = std::stoi(values[0]);
        const Setting setting{std::stod(values[1]), std::stoi(values[2]), std::stod(values[3])};
        if(!std::isfinite(setting.energy) || setting.energy <= 0.0 || !std::isfinite(setting.position)){
            throw std::runtime_error("Invalid metadata setting: " + line);
        }
        if(!settings.emplace(run, setting).second) throw std::runtime_error("Duplicate metadata run: " + values[0]);
    }
    return settings;
}

std::string ReadNamed(TFile& file, const std::string& name)
{
    auto* value = dynamic_cast<TNamed*>(file.Get(name.c_str()));
    if(!value) throw std::runtime_error("Missing TNamed metadata: " + name);
    return value->GetTitle();
}

Run ReadRun(const fs::path& path, const std::map<int, Setting>& settings)
{
    Run run;
    run.input = fs::canonical(path);
    std::unique_ptr<TFile> file(TFile::Open(run.input.c_str(), "READ"));
    if(!file || file->IsZombie()) throw std::runtime_error("Cannot open ROOT input: " + path.string());
    run.number = ReadNamed(*file, "run_number");
    for(const auto& name : kConditionNames) run.metadata[name] = ReadNamed(*file, name);
    if(run.metadata.at("strip_reconstruction_condition") != "Jps2026AlignmentStrip"
       || run.metadata.at("pixel_reconstruction_condition") != "Shower2HitJps2026Alignment"){
        throw std::runtime_error("Central selection requires JPS2026 through_event input: " + path.string());
    }
    const auto snapshot = Json::parse(ReadNamed(*file, "alignment_constants_mm"));
    if(snapshot.at("version") != "JPS2026" || snapshot.at("unit") != "mm"){
        throw std::runtime_error("Expected saved JPS2026 alignment in mm");
    }
    run.metadata["alignment_snapshot"] = snapshot;
    if(IsSingleRun(run.number)){
        const auto found = settings.find(std::stoi(run.number));
        if(found != settings.end()) run.setting = found->second;
        else run.response_note = "run_not_in_metadata";
    }else{
        run.response_note = "merged_or_non_numeric_run: no unique energy/position assigned; distributions only";
    }
    auto* tree = dynamic_cast<TTree*>(file->Get("tree"));
    if(!tree) throw std::runtime_error("Missing tree: " + path.string());
    Event event{};
    const std::array<std::pair<const char*, void*>, 4> branches = {{
        {"total_charge_front", &event.front}, {"total_charge_back", &event.back},
        {"n_hit_ch_front", &event.n_front}, {"n_hit_ch_back", &event.n_back}
    }};
    tree->SetBranchStatus("*", false);
    for(const auto& [name, address] : branches){
        if(!tree->GetBranch(name)){
            throw std::runtime_error(path.string() + ": missing branch " + name + "; input is not regenerated automatically");
        }
        const auto* leaf = tree->GetLeaf(name);
        const std::string expected = std::string(name).find("total_charge") == 0 ? "Double_t" : "Int_t";
        if(!leaf || leaf->GetTypeName() != expected || leaf->GetLenStatic() != 1 || leaf->GetLeafCount()){
            throw std::runtime_error("Expected scalar " + expected + " branch: " + name);
        }
        tree->SetBranchStatus(name, true);
        if(tree->SetBranchAddress(name, address) < 0) throw std::runtime_error("Branch type mismatch: " + std::string(name));
    }
    const std::array<const char*, 4> position_names = {
        "extrapolated_front_x", "extrapolated_front_y", "extrapolated_back_x", "extrapolated_back_y"
    };
    std::array<double, 4> position{};
    const std::array<double, 4> offsets = {
        snapshot.at("dut_front").at("x").get<double>(), snapshot.at("dut_front").at("y").get<double>(),
        snapshot.at("dut_back").at("x").get<double>(), snapshot.at("dut_back").at("y").get<double>()
    };
    for(std::size_t i = 0; i < position.size(); ++i){
        const auto* leaf = tree->GetLeaf(position_names[i]);
        if(!leaf || std::string(leaf->GetTypeName()) != "Double_t" || leaf->GetLenStatic() != 1 || leaf->GetLeafCount()){
            throw std::runtime_error("Expected scalar Double_t branch: " + std::string(position_names[i]));
        }
        if(!std::isfinite(offsets[i])) throw std::runtime_error("Non-finite saved alignment offset");
        tree->SetBranchStatus(position_names[i], true);
        if(tree->SetBranchAddress(position_names[i], &position[i]) < 0) throw std::runtime_error("Cannot bind extrapolated position");
    }
    run.input_entries = tree->GetEntries();
    run.events.reserve(tree->GetEntries());
    for(Long64_t entry = 0; entry < tree->GetEntries(); ++entry){
        if(tree->GetEntry(entry) <= 0) throw std::runtime_error("Cannot read input entry: " + path.string());
        if(!std::isfinite(event.front) || !std::isfinite(event.back) || !std::isfinite(event.front + event.back)){
            throw std::runtime_error(path.string() + ": non-finite charge at entry " + std::to_string(entry) + "; aborting rather than selecting events");
        }
        bool in_central_region = true;
        for(std::size_t i = 0; i < position.size(); ++i){
            const double centered = position[i] + offsets[i];
            if(!std::isfinite(centered)) throw std::runtime_error("Non-finite extrapolated position: " + path.string());
            // Inclusive box in the DUT-centered coordinates, not the stored global coordinates.
            // Compare in the saved frame to avoid losing an inclusive endpoint
            // to cancellation (e.g. 2.70 - 1.70 can exceed 1 by one ULP).
            if(position[i] < -1.0 - offsets[i] || position[i] > 1.0 - offsets[i]) in_central_region = false;
        }
        if(in_central_region) run.events.push_back(event);
    }
    return run;
}

double Quantile(const std::vector<double>& sorted, double probability)
{
    if(sorted.empty()) return kNan;
    const double index = probability * (sorted.size() - 1);
    const auto low = static_cast<std::size_t>(std::floor(index));
    const auto high = static_cast<std::size_t>(std::ceil(index));
    return sorted[low] + (index - low) * (sorted[high] - sorted[low]);
}

Statistics Summarize(std::vector<double> values)
{
    Statistics stats;
    stats.n = values.size();
    if(values.empty()) return stats;
    std::sort(values.begin(), values.end());
    long double total = 0.0L;
    for(double value : values) total += value;
    const long double mean = total / values.size();
    long double squared = 0.0L;
    long double squared_zero = 0.0L;
    for(double value : values){
        const long double delta = value - mean;
        squared += delta * delta;
        squared_zero += static_cast<long double>(value) * value;
    }
    stats.mean = mean;
    stats.stddev = std::sqrt(squared / values.size());
    stats.rms_zero = std::sqrt(squared_zero / values.size());
    if(values.size() > 1){
        stats.sample_stddev = std::sqrt(squared / (values.size() - 1));
        stats.stderr = stats.sample_stddev / std::sqrt(values.size());
    }
    stats.median = Quantile(values, 0.5);
    stats.q16 = Quantile(values, 0.16);
    stats.q84 = Quantile(values, 0.84);
    stats.minimum = values.front();
    stats.maximum = values.back();
    return stats;
}

Statistics Summarize(const std::vector<const Event*>& events, std::size_t channel)
{
    std::vector<double> values;
    values.reserve(events.size());
    for(const auto* event : events) values.push_back(event->Charge(channel));
    return Summarize(std::move(values));
}

void WriteStatsHeader(std::ostream& stream)
{
    stream << "n,mean_charge,stddev_population,sample_stddev,mean_stderr,rms_about_zero,"
           << "median,q16,q84,half_width_68,min_charge,max_charge,stddev_over_abs_mean,half68_over_abs_median";
}

void WriteStats(std::ostream& stream, const Statistics& stats)
{
    stream << stats.n;
    for(double value : {stats.mean, stats.stddev, stats.sample_stddev, stats.stderr, stats.rms_zero,
                       stats.median, stats.q16, stats.q84, stats.Half68(), stats.minimum, stats.maximum,
                       stats.mean != 0.0 ? stats.stddev / std::abs(stats.mean) : kNan,
                       stats.median != 0.0 ? stats.Half68() / std::abs(stats.median) : kNan}){
        stream << ',' << Number(value);
    }
}

LinearFit FitResponse(const std::vector<const Group*>& groups, std::size_t channel)
{
    LinearFit fit;
    fit.n = groups.size();
    fit.ndf = std::max(0, static_cast<int>(fit.n) - 2);
    if(groups.size() < 2) return fit;
    const bool weighted = std::all_of(groups.begin(), groups.end(), [channel](const Group* group){
        return std::isfinite(group->stats[channel].stderr) && group->stats[channel].stderr > 0.0;
    });
    fit.weighting = weighted ? "inverse_mean_stderr_squared" : "unweighted_all_points";
    auto weight = [&](const Group* group){
        const long double error = group->stats[channel].stderr;
        return weighted ? 1.0L / (error * error) : 1.0L;
    };
    long double sw = 0.0L, sx = 0.0L, sy = 0.0L;
    for(const auto* group : groups){
        const auto w = weight(group);
        sw += w;
        sx += w * group->setting.energy;
        sy += w * group->stats[channel].mean;
    }
    const auto mx = sx / sw;
    const auto my = sy / sw;
    long double sxx = 0.0L, sxy = 0.0L;
    for(const auto* group : groups){
        const long double dx = group->setting.energy - mx;
        sxx += weight(group) * dx * dx;
        sxy += weight(group) * dx * (group->stats[channel].mean - my);
    }
    if(sxx <= 0.0L) return fit;
    fit.slope = sxy / sxx;
    fit.intercept = my - fit.slope * mx;
    fit.objective = 0.0;
    for(const auto* group : groups){
        const double delta = group->stats[channel].mean - (fit.slope * group->setting.energy + fit.intercept);
        fit.objective += weight(group) * delta * delta;
    }
    const double scale = weighted ? 1.0 : (fit.ndf > 0 ? fit.objective / fit.ndf : kNan);
    fit.slope_error = std::sqrt(scale / sxx);
    fit.intercept_error = std::sqrt(scale * (1.0L / sw + mx * mx / sxx));
    fit.covariance = -scale * mx / sxx;
    fit.valid = std::isfinite(fit.slope) && std::isfinite(fit.intercept);
    fit.status = fit.valid ? "ok" : "non_finite_fit";
    return fit;
}

std::pair<double, double> Range(const std::vector<const Event*>& events, std::size_t channel)
{
    double low = std::numeric_limits<double>::infinity();
    double high = -low;
    for(const auto* event : events){
        low = std::min(low, event->Charge(channel));
        high = std::max(high, event->Charge(channel));
    }
    if(events.empty()) return {0.0, 1.0};
    const double padding = high > low ? 0.02 * (high - low) : std::max(1.0, std::abs(low) * 0.02);
    return {(low - padding) * plot_options.ChargeScale(), (high + padding) * plot_options.ChargeScale()};
}

Json Description(const std::string& title, const std::string& x, const std::string& y,
                 const std::string& operation, const std::string& values, const std::string& aggregation)
{
    return {
        {"title", title}, {"x", x}, {"y", y}, {"operation", operation}, {"fill", values},
        {"aggregation", aggregation}, {"color", "各padはfront / back。色と凡例は系列を示す。"},
        {"population", "保存済み6層貫通イベントのうち、DUT中心基準のfront/back各X/Y外挿位置がすべて−1以上＋1以下 mm。再構成位置・chargeには追加カットなし。"},
        {"notes", Json::array()}, {"sources", {"run_summary.csv", "condition_summary.csv", "analysis.root", "conditions.json"}}
    };
}

class Report {
public:
    explicit Report(const fs::path& output): output_(output), root_((output / "analysis.root").c_str(), "RECREATE")
    {
        if(root_.IsZombie()) throw std::runtime_error("Cannot create analysis.root");
    }

    void Save(TCanvas& canvas, const fs::path& relative, Json description)
    {
        fs::create_directories((output_ / relative).parent_path());
        canvas.Modified();
        canvas.Update();
        root_.cd();
        if(canvas.Write() <= 0) throw std::runtime_error("Cannot write ROOT canvas");
        for(const auto& extension : {".png", ".pdf"}){
            const std::string name = relative.generic_string() + extension;
            canvas.SaveAs((output_ / name).c_str());
            if(!fs::is_regular_file(output_ / name) || fs::file_size(output_ / name) == 0){
                throw std::runtime_error("Missing figure: " + name);
            }
            description["file"] = name;
            description["root_objects"] = {canvas.GetName()};
            plots_.push_back(description);
        }
        canvas.Clear();
    }

    void Finish(const Json& conditions)
    {
        root_.Write();
        root_.Close();
        WriteJson(output_ / "conditions.json", conditions);
        WriteJson(output_ / "plot_descriptions.json", {
            {"schema_version", 1}, {"analysis", "energy_response_central"}, {"conditions_file", "conditions.json"},
            {"effective_conditions", conditions}, {"plots", plots_}
        });
        auto guide = OpenText(output_ / "PLOTS.md");
        guide << "# エネルギー応答解析の図\n\n"
              << "条件と入力一覧：[conditions.json](conditions.json)。DUT中心基準の外挿位置4座標すべてに−1〜＋1 mm（境界を含む）を要求します。\n\n"
              << "CSVのQは保存済み積分値 [ADC*sample]。図のみCへ換算しFront/Backを表示。W=0とsumは非表示。\n"
              << "stddev_populationは平均からの標準偏差（分母N）、sample_stddevは分母N−1、"
              << "rms_about_zeroはsqrt(mean(Q²))です。分布の標準偏差と原点からのRMSは異なります。\n"
              << "平均の誤差棒はsample_stddev/√N。中央値と幅には誤差棒を付けません。\n"
              << "N=1の平均は描きますがSEMは未定義なので誤差棒を付けません。\n"
              << "q16/q84はソートした生データの(N−1)p番目を線形補間し、half_width_68=(q84−q16)/2です。\n"
              << "同条件・同エネルギーのRunは全イベントを合算します。Runごとの平均の等重み平均ではありません。\n"
              << "結合Run・メタデータ未登録Runは分布のみ。応答曲線には重複して加えません。\n"
              << "エネルギーが1点しかない系列も出力しますが、直線フィットと較正後の幅は算出しません。\n"
              << "不足データはnan、JSONではnullです。最低イベント件数のカットはありません。\n\n";
        for(const auto& plot : plots_){
            guide << "## [" << plot["file"].get<std::string>() << "](" << plot["file"].get<std::string>() << ")\n\n"
                  << plot["title"].get<std::string>() << "\n\n";
            for(const auto& [label, key] : std::array<std::pair<const char*, const char*>, 7>{{
                {"横軸", "x"}, {"縦軸", "y"}, {"描画方式", "operation"}, {"Fill／描画する値", "fill"},
                {"集計・規格化・誤差", "aggregation"}, {"色・凡例", "color"}, {"母集団", "population"}
            }}) guide << "- " << label << "：" << plot[key].get<std::string>() << '\n';
            guide << "- ROOT canvas：`" << plot["root_objects"][0].get<std::string>() << "`（analysis.root内）\n";
            for(const auto& note : plot["notes"]) guide << "- 補足：" << note.get<std::string>() << '\n';
            guide << "- 参照：" << plot["sources"].dump() << "\n\n";
        }
        guide.close();
        auto complete = OpenText(output_ / "COMPLETE");
        complete << "energy_response_central\n";
    }

private:
    fs::path output_;
    TFile root_;
    Json plots_ = Json::array();
};

void EmptyMessage(const std::string& text)
{
    TLatex label;
    label.SetNDC();
    label.SetTextSize(0.04);
    label.DrawLatex(0.15, 0.5, text.c_str());
}

void DrawRun(Report& report, const Run& run)
{
    if(run.setting && run.setting->nw == 0) return;
    const std::string tag = run.condition + "_run_" + SafeName(run.number);
    const fs::path directory = fs::path("runs") / run.condition / ("run_" + SafeName(run.number));
    std::vector<const Event*> events;
    for(const auto& event : run.events) events.push_back(&event);
    std::array<std::unique_ptr<TH1D>, 3> histograms;
    TCanvas distributions((tag + "_charge").c_str(), "Charge distributions", 1200, 500);
    distributions.Divide(2, 1);
    for(std::size_t channel = 0; channel < 2; ++channel){
        const auto [low, high] = Range(events, channel);
        histograms[channel] = std::make_unique<TH1D>((tag + "_" + kChannels[channel]).c_str(),
            ("Run " + run.number + " " + kChannels[channel] + ";Charge [C];Events / bin").c_str(), kBins, low, high);
        for(const auto& event : run.events) histograms[channel]->Fill(event.Charge(channel) * plot_options.ChargeScale());
        distributions.cd(channel + 1);
        histograms[channel]->SetLineColor(kBlue + 1);
        histograms[channel]->Draw("HIST");
    }
    auto description = Description("Run " + run.number + " のcharge分布", "合計charge [C]", "イベント数 / bin",
        "event_histogram", "各イベントについてTH1.Fill(Q, 1)。front・backを別padに描く。",
        "生の件数。規格化なし。80等幅ビン。全値が収まる範囲をデータから決定。誤差棒なし。");
    description["input_files"] = {run.input.string()};
    description["condition_id"] = run.condition;
    description["run_number"] = run.number;
    report.Save(distributions, directory / "charge_distributions", description);

    const auto [front_low, front_high] = Range(events, 0);
    const auto [back_low, back_high] = Range(events, 1);
    TH2D correlation((tag + "_front_back_hist").c_str(),
        ("Run " + run.number + ";Front charge [C];Back charge [C]").c_str(),
        kBins, front_low, front_high, kBins, back_low, back_high);
    for(const auto& event : run.events) correlation.Fill(event.front * plot_options.ChargeScale(), event.back * plot_options.ChargeScale());
    TCanvas canvas((tag + "_front_back").c_str(), "Front/back charge correlation", 800, 650);
    canvas.SetRightMargin(0.15);
    correlation.Draw("COLZ");
    description = Description("Run " + run.number + " の前後charge相関", "front charge [C]", "back charge [C]",
        "event_histogram", "各イベントについてTH2.Fill(Q_front, Q_back, 1)。", "ビンごとの生のイベント件数。規格化なし。空ビンは0。");
    description["color"] = "カラーバーは各ビンのイベント数。平均chargeではない。";
    description["input_files"] = {run.input.string()};
    description["condition_id"] = run.condition;
    report.Save(canvas, directory / "front_back_correlation", description);

    std::array<std::unique_ptr<TH2D>, 2> hit_histograms;
    TCanvas hits((tag + "_nhit_charge").c_str(), "Hit count and charge", 1200, 550);
    hits.Divide(2, 1);
    for(std::size_t channel = 0; channel < 2; ++channel){
        int n_min = 0, n_max = 0;
        for(const auto& event : run.events){
            const int n = channel == 0 ? event.n_front : event.n_back;
            n_min = std::min(n_min, n);
            n_max = std::max(n_max, n);
        }
        const auto [low, high] = Range(events, channel);
        hit_histograms[channel] = std::make_unique<TH2D>((tag + "_nhit_" + kChannels[channel]).c_str(),
            (kChannels[channel] + ";Hit channels;Charge [C]").c_str(), n_max - n_min + 1, n_min - 0.5, n_max + 0.5, kBins, low, high);
        for(const auto& event : run.events){
            hit_histograms[channel]->Fill(channel == 0 ? event.n_front : event.n_back, event.Charge(channel) * plot_options.ChargeScale());
        }
        hits.cd(channel + 1)->SetRightMargin(0.15);
        hit_histograms[channel]->Draw("COLZ");
    }
    description = Description("Run " + run.number + " のヒットch数とcharge", "保存済みn_hit_ch_front/back [ch]", "対応する合計charge [C]",
        "event_histogram", "各イベントについてTH2.Fill(n_hit_ch, Q, 1)。前後を別padに描く。", "生のイベント件数。規格化なし。ch数は整数ごとに1ビン。");
    description["color"] = "各ビンのイベント数。ヒット選別は保存済みの条件を引き継ぐ。";
    description["input_files"] = {run.input.string()};
    description["condition_id"] = run.condition;
    report.Save(hits, directory / "nhit_vs_charge", description);
}

void DrawOverlay(Report& report, const std::vector<const Group*>& groups, const fs::path& directory, const std::string& tag)
{
    if(groups.front()->setting.nw == 0) return;
    std::vector<std::unique_ptr<TH1D>> histograms;
    std::vector<std::unique_ptr<TLegend>> legends;
    TCanvas canvas((tag + "_overlay").c_str(), "Energy distributions", 1200, 500);
    canvas.Divide(2, 1);
    const std::array<int, 8> colors = {kBlue + 1, kRed + 1, kGreen + 2, kMagenta + 1, kOrange + 7, kCyan + 2, kViolet, kBlack};
    const std::string label = " (W=" + std::to_string(groups.front()->setting.nw)
        + ", position=" + Number(groups.front()->setting.position) + ")";
    Json contributors = Json::array();
    for(const auto* group : groups) for(const auto* run : group->runs) contributors.push_back(run->input.string());
    for(std::size_t channel = 0; channel < 2; ++channel){
        canvas.cd(channel + 1);
        std::vector<const Event*> all_events;
        for(const auto* group : groups) all_events.insert(all_events.end(), group->events.begin(), group->events.end());
        const auto [low, high] = Range(all_events, channel);
        auto legend = std::make_unique<TLegend>(0.62, 0.62, 0.88, 0.88);
        legend->SetBorderSize(0);
        double maximum = 0.0;
        std::vector<TH1D*> local;
        for(std::size_t i = 0; i < groups.size(); ++i){
            auto hist = std::make_unique<TH1D>((tag + "_" + kChannels[channel] + "_energy_" + std::to_string(i)).c_str(),
                (kChannels[channel] + label + ";Charge [C];Fraction / bin").c_str(), kBins, low, high);
            for(const auto* event : groups[i]->events) hist->Fill(event->Charge(channel) * plot_options.ChargeScale());
            hist->Scale(1.0 / groups[i]->events.size());
            hist->SetLineColor(colors[i % colors.size()]);
            hist->SetLineWidth(2);
            maximum = std::max(maximum, hist->GetMaximum());
            legend->AddEntry(hist.get(), (Number(groups[i]->setting.energy) + " GeV").c_str(), "l");
            local.push_back(hist.get());
            histograms.push_back(std::move(hist));
        }
        for(std::size_t i = 0; i < local.size(); ++i){
            local[i]->SetMinimum(0.0);
            local[i]->SetMaximum(maximum * 1.15);
            local[i]->Draw(i == 0 ? "HIST" : "HIST SAME");
        }
        legend->Draw();
        legends.push_back(std::move(legend));
    }
    auto description = Description("同じW枚数・入射位置でのエネルギー別charge分布", "charge [C]", "イベント割合 / bin",
        "event_histogram", "各イベントのQを80等幅ビンにFillしてから、各エネルギーの全イベント数で割る。",
        "各エネルギーの全ビン和が1。ビン幅では割らないため確率密度ではない。同条件Runのイベントを合算。誤差棒なし。");
    description["input_files"] = contributors;
    description["family_id"] = tag;
    description["condition_id"] = groups.front()->condition;
    description["nw"] = groups.front()->setting.nw;
    description["position"] = groups.front()->setting.position;
    description["notes"].push_back("各pad内でエネルギー間のビン境界を共通化。色は凡例のエネルギー。");
    report.Save(canvas, directory / "charge_distributions_overlay", description);
}

void DrawResponse(Report& report, const std::vector<const Group*>& groups, const fs::path& directory,
                  const std::string& tag, std::ostream& fits, std::ostream& points)
{
    DrawOverlay(report, groups, directory, tag);
    std::array<LinearFit, 3> fit_results;
    for(std::size_t channel = 0; channel < 3; ++channel){
        const auto fit = FitResponse(groups, channel);
        fit_results[channel] = fit;
        fits << tag << ',' << kChannels[channel] << ',' << fit.status << ',' << fit.weighting << ',' << fit.n
             << ',' << Number(fit.slope) << ',' << Number(fit.intercept) << ',' << Number(fit.slope_error)
             << ',' << Number(fit.intercept_error) << ',' << Number(fit.covariance) << ',' << Number(fit.objective) << ',' << fit.ndf << '\n';
        for(const auto* group : groups){
            const auto& stats = group->stats[channel];
            const double prediction = fit.valid ? fit.slope * group->setting.energy + fit.intercept : kNan;
            const double residual = prediction != 0.0 ? 100.0 * (stats.mean - prediction) / prediction : kNan;
            const double error = prediction != 0.0 ? 100.0 * stats.stderr / std::abs(prediction) : kNan;
            const double scale = fit.valid && fit.slope != 0.0 ? std::abs(fit.slope) * group->setting.energy : kNan;
            points << tag << ',' << kChannels[channel] << ',' << Number(group->setting.energy) << ',' << Number(prediction)
                   << ',' << Number(residual) << ',' << Number(error) << ',' << Number(stats.stddev / scale)
                   << ',' << Number(stats.Half68() / scale) << '\n';
        }
    }

    if(groups.front()->setting.nw == 0) return;

    const std::array<std::string, 5> names = {"response", "linearity", "relative_charge_width", "calibrated_resolution", "response_per_energy"};
    const std::array<std::string, 5> y_titles = {"Charge [C]", "(Mean - fit) / fit [%]", "Relative charge width [%]", "Width / (|slope| E) [%]", "Charge / energy [C / GeV]"};
    const std::array<std::string, 5> titles = {"エネルギー応答（平均・中央値）", "一次式に対する応答の相対残差", "chargeの相対的な分布幅", "一次較正を仮定したエネルギーの相対幅", "入射エネルギーあたりのcharge応答"};
    const std::string label = " (W=" + std::to_string(groups.front()->setting.nw)
        + ", position=" + Number(groups.front()->setting.position) + ")";
    for(std::size_t kind = 0; kind < names.size(); ++kind){
        std::vector<std::unique_ptr<TGraphErrors>> graphs;
        std::vector<std::unique_ptr<TF1>> lines;
        std::vector<std::unique_ptr<TLegend>> legends;
        TCanvas canvas((tag + "_" + names[kind]).c_str(), names[kind].c_str(), 1200, 500);
        canvas.Divide(2, 1);
        for(std::size_t channel = 0; channel < 2; ++channel){
            auto* pad = canvas.cd(channel + 1);
            pad->SetLeftMargin(0.18);
            pad->SetRightMargin(0.05);
            pad->SetBottomMargin(0.14);
            const auto& fit = fit_results[channel];
            auto first = std::make_unique<TGraphErrors>();
            auto second = std::make_unique<TGraphErrors>();
            first->SetName((tag + "_" + names[kind] + "_" + kChannels[channel] + "_first").c_str());
            second->SetName((tag + "_" + names[kind] + "_" + kChannels[channel] + "_second").c_str());
            first->SetTitle((kChannels[channel] + label + ";Beam energy [GeV];" + y_titles[kind]).c_str());
            first->SetMarkerStyle(20);
            first->SetMarkerColor(kBlue + 1);
            first->SetLineColor(kBlue + 1);
            second->SetMarkerStyle(24);
            second->SetMarkerColor(kRed + 1);
            second->SetLineColor(kRed + 1);
            double y_min = 0.0, y_max = 0.0;
            for(const auto* group : groups){
                const auto& stats = group->stats[channel];
                const double energy = group->setting.energy;
                double y = kNan, other = kNan, error = 0.0;
                if(kind == 0){
                    y = stats.mean;
                    other = stats.median;
                    error = std::isfinite(stats.stderr) ? stats.stderr : 0.0;
                }else if(kind == 1 && fit.valid){
                    const double prediction = fit.slope * energy + fit.intercept;
                    if(prediction != 0.0){
                        y = 100.0 * (stats.mean - prediction) / prediction;
                        error = std::isfinite(stats.stderr) ? 100.0 * stats.stderr / std::abs(prediction) : 0.0;
                    }
                }else if(kind == 2){
                    if(stats.mean != 0.0) y = 100.0 * stats.stddev / std::abs(stats.mean);
                    if(stats.median != 0.0) other = 100.0 * stats.Half68() / std::abs(stats.median);
                }else if(kind == 3 && fit.valid && fit.slope != 0.0){
                    y = 100.0 * stats.stddev / (std::abs(fit.slope) * energy);
                    other = 100.0 * stats.Half68() / (std::abs(fit.slope) * energy);
                }else if(kind == 4){
                    y = stats.mean / energy;
                    other = stats.median / energy;
                    error = std::isfinite(stats.stderr) ? stats.stderr / energy : 0.0;
                }
                if(kind == 0 || kind == 4){
                    y *= plot_options.ChargeScale();
                    other *= plot_options.ChargeScale();
                    error *= plot_options.ChargeScale();
                }
                if(std::isfinite(y)){
                    const int index = first->GetN();
                    first->SetPoint(index, energy, y);
                    first->SetPointError(index, 0.0, error);
                    y_min = std::min(y_min, y - error);
                    y_max = std::max(y_max, y + error);
                }
                if(std::isfinite(other)){
                    second->SetPoint(second->GetN(), energy, other);
                    y_min = std::min(y_min, other);
                    y_max = std::max(y_max, other);
                }
            }
            auto legend = std::make_unique<TLegend>(0.23, 0.72, 0.78, 0.89);
            legend->SetBorderSize(0);
            legend->SetTextSize(0.028);
            if(first->GetN() || second->GetN()){
                if(y_max == y_min){y_min -= 1.0; y_max += 1.0;}
                const double margin = 0.15 * (y_max - y_min);
                double frame_min = kind == 0 ? 0.0 : (y_min < 0.0 ? y_min - margin : 0.0);
                double frame_max = y_max + margin;
                if(kind == 0 && plot_options.response_y_max){
                    frame_min = 0.0;
                    frame_max = (*plot_options.response_y_max)[channel];
                    double required_max = y_max;
                    double required_min = y_min;
                    if(fit.valid){
                        for(double energy : {groups.front()->setting.energy, groups.back()->setting.energy}){
                            const double prediction = (fit.slope * energy + fit.intercept) * plot_options.ChargeScale();
                            required_max = std::max(required_max, prediction);
                            required_min = std::min(required_min, prediction);
                        }
                    }
                    if(required_min < frame_min || required_max > frame_max)
                        throw std::runtime_error("Requested response axis would hide data, SEM or fit: " + tag + "/" + kChannels[channel]);
                }
                auto* frame = canvas.cd(channel + 1)->DrawFrame(0.0, frame_min,
                    groups.back()->setting.energy + 0.2, frame_max);
                frame->SetTitle(first->GetTitle());
                frame->GetXaxis()->SetTitle("Beam energy [GeV]");
                frame->GetYaxis()->SetTitle(y_titles[kind].c_str());
                frame->GetXaxis()->SetTitleSize(0.035);
                frame->GetYaxis()->SetTitleSize(0.035);
                frame->GetYaxis()->SetTitleOffset(1.5);
                frame->GetYaxis()->CenterTitle();
                if(first->GetN()) first->Draw("P SAME");
                if(second->GetN()) second->Draw("P SAME");
                if(kind == 0 || kind == 4){
                    legend->AddEntry(first.get(), kind == 0 ? "Mean +/- SEM" : "Mean / E +/- SEM / E", "pe");
                    legend->AddEntry(second.get(), kind == 0 ? "Median" : "Median / E", "p");
                    if(kind == 0 && fit.valid){
                        auto line = std::make_unique<TF1>((tag + "_line_" + kChannels[channel]).c_str(), "[0]*x+[1]",
                            groups.front()->setting.energy, groups.back()->setting.energy);
                        line->SetParameters(fit.slope * plot_options.ChargeScale(), fit.intercept * plot_options.ChargeScale());
                        line->SetLineColor(kBlue + 1);
                        line->Draw("SAME");
                        legend->AddEntry(line.get(), "Mean: Q = a E + b", "l");
                        lines.push_back(std::move(line));
                    }
                }else if(kind == 1){
                    legend->AddEntry(first.get(), "Mean residual +/- SEM/|fit|", "pe");
                    auto line = std::make_unique<TF1>((tag + "_zero_" + kChannels[channel]).c_str(), "0",
                        0.0, groups.back()->setting.energy + 0.2);
                    line->SetLineStyle(2);
                    line->Draw("SAME");
                    lines.push_back(std::move(line));
                }else{
                    legend->AddEntry(first.get(), kind == 2 ? "Stddev / |mean|" : "Stddev / (|a| E)", "p");
                    legend->AddEntry(second.get(), kind == 2 ? "Half68 / |median|" : "Half68 / (|a| E)", "p");
                }
                legend->Draw();
            }else{
                EmptyMessage((kChannels[channel] + ": not defined / insufficient energies").c_str());
            }
            graphs.push_back(std::move(first));
            graphs.push_back(std::move(second));
            legends.push_back(std::move(legend));
        }
        auto description = Description(titles[kind], "入射エネルギー [GeV]", y_titles[kind], "graph",
            "同一保存条件・W枚数・入射位置・エネルギーの全イベントを集計し、エネルギーごとに1点。イベント単位のFillではない。",
            "中央領域の採用イベントを同条件Run間で合算。位置以外の追加品質条件・最低件数カットなし。");
        if(kind == 0 && plot_options.response_y_max)
            description["response_y_max_front_back_sum"] = *plot_options.response_y_max;
        description["family_id"] = tag;
        description["condition_id"] = groups.front()->condition;
        description["nw"] = groups.front()->setting.nw;
        description["position"] = groups.front()->setting.position;
        description["sources"].push_back("response_fits.csv");
        description["sources"].push_back("response_points.csv");
        if(kind == 0){
            description["notes"] = {"青：平均±sample_stddev/√N、赤：中央値（誤差棒なし）。横誤差なし。",
                "一次式Q=aE+bで平均をフィット。全点でSEM>0なら1/SEM²重み。SEMが未定義／0の点があれば全点を等重みにする。",
                "2エネルギー以上でのみフィット。切片は自由。フィットは中央値には適用しない。"};
        }else if(kind == 1){
            description["notes"] = {"100×(平均charge−一次式の予測値)/予測値。破線は0。",
                "誤差棒は100×SEM/|予測値|のみ。同じデータから得たフィットとの共分散やパラメータ誤差は含めない。",
                "予測値0またはフィット未成立の点は描かず、CSVにはnanを記録する。"};
        }else if(kind == 2){
            description["notes"] = {"青：100×stddev_population/|mean|。赤：100×half_width_68/|median|。誤差棒なし。",
                "較正前のchargeの相対幅。切片がある場合、エネルギー分解能とは一致しない。分母0は未定義。"};
        }else if(kind == 3){
            description["notes"] = {"E_rec=(Q−b)/aの一次較正を仮定。青：100×stddev_population/(|a|E)、赤：100×half_width_68/(|a|E)。",
                "同じデータから較正と幅を算出した記述的評価。独立データによる性能検証ではない。幅・較正パラメータの誤差棒は付けない。",
                "フィット未成立または傾き0は未定義。傾きの正負で点を選別しない。"};
        }else{
            description["notes"] = {"青：平均charge/E（誤差棒はSEM/E）、赤：中央値/E（誤差棒なし）。横誤差なし。",
                "入射エネルギーあたりの応答。切片を持つ一次応答の場合にも一定にはならない。"};
        }
        report.Save(canvas, directory / names[kind], description);
    }
}

} // namespace

int main(int argc, char* argv[])
{
    if(argc == 2 && std::string(argv[1]) == "--help"){
        std::cout << "Usage: " << argv[0] << " input.root_or_directory output_directory [run_metadata.csv] [--response-y-max FRONT BACK SUM] [--full-scale-v V] [--sampling-rate-gsps GSPS] [--impedance-ohm OHM]\n"
                  << "Reads JPS2026 direct .root children; all four DUT-centered extrapolated coordinates must lie in [-1,1] mm. Output must be new or empty.\n";
        return 0;
    }
    if(argc < 3){
        std::cerr << "Usage: " << argv[0] << " input.root_or_directory output_directory [run_metadata.csv] [--response-y-max FRONT BACK SUM] [--full-scale-v V] [--sampling-rate-gsps GSPS] [--impedance-ohm OHM]\n";
        return 1;
    }
    try{
        plot_options = energy_response::ReadPlotOptions(argc, argv);
        const fs::path input = fs::absolute(argv[1]);
        const fs::path output = fs::absolute(argv[2]);
        if(fs::exists(output) && (!fs::is_directory(output) || !fs::is_empty(output))){
            throw std::runtime_error("Output is not empty; choose a new directory: " + output.string());
        }
        const fs::path metadata_path = plot_options.metadata ? fs::canonical(*plot_options.metadata) : FindMetadata(input);
        const auto settings = ReadMetadata(metadata_path);
        std::vector<fs::path> files;
        if(fs::is_directory(input)){
            for(const auto& entry : fs::directory_iterator(input)){
                if(entry.is_regular_file() && entry.path().extension() == ".root") files.push_back(entry.path());
            }
        }else if(fs::is_regular_file(input)){
            files.push_back(input);
        }
        std::sort(files.begin(), files.end());
        if(files.empty()) throw std::runtime_error("No ROOT input files");
        std::vector<Run> runs;
        std::map<std::string, std::string> condition_ids;
        Json conditions_by_id = Json::object();
        std::set<std::pair<std::string, std::string>> seen;
        std::set<fs::path> seen_paths;
        for(const auto& file : files){
            if(!seen_paths.insert(fs::canonical(file)).second) throw std::runtime_error("Duplicate input file: " + file.string());
            Run run = ReadRun(file, settings);
            const auto key = run.metadata.dump();
            if(!condition_ids.count(key)){
                const auto id = "condition_" + std::to_string(condition_ids.size() + 1);
                condition_ids[key] = id;
                conditions_by_id[id] = run.metadata;
            }
            run.condition = condition_ids.at(key);
            if(!seen.emplace(run.condition, run.number).second) throw std::runtime_error("Duplicate Run in the same condition: " + run.number);
            std::cout << "Read Run " << run.number << ": " << run.events.size() << " / " << run.input_entries << " events selected";
            if(!run.setting) std::cout << " (distributions only: " << run.response_note << ')';
            std::cout << '\n';
            runs.push_back(std::move(run));
        }
        using GroupKey = std::tuple<std::string, int, double, double>;
        std::map<GroupKey, Group> groups;
        for(const auto& run : runs){
            if(!run.setting || run.events.empty()) continue;
            const auto& setting = *run.setting;
            auto& group = groups[{run.condition, setting.nw, setting.position, setting.energy}];
            group.condition = run.condition;
            group.setting = setting;
            group.runs.push_back(&run);
            for(const auto& event : run.events) group.events.push_back(&event);
        }
        for(auto& [key, group] : groups){
            for(std::size_t channel = 0; channel < 3; ++channel) group.stats[channel] = Summarize(group.events, channel);
        }
        fs::create_directories(output);
        Json conditions = {
            {"analysis", "energy_response_central"}, {"input", input.string()}, {"metadata_file", metadata_path.string()},
            {"histogram_bins", kBins}, {"quality_cuts", {"inclusive DUT-centered extrapolated box: all front/back X/Y in [-1,1] mm"}}, {"event_selection", "stored six-through reconstructed events passing the central extrapolated-position box"},
            {"position_selection", {{"coordinates", {"extrapolated_front_x", "extrapolated_front_y", "extrapolated_back_x", "extrapolated_back_y"}}, {"transform", "centered = saved position + saved DUT alignment offset"}, {"lower_mm", -1.0}, {"upper_mm", 1.0}, {"boundaries", "inclusive"}, {"combine", "AND across all four coordinates"}}},
            {"charge_definition", "saved total_charge_front/back; sum=front+back; no re-integration, gain correction or threshold changes"},
            {"charge_unit", "ADC*sample (saved waveform integral)"},
            { "plot_charge_unit", "C"}, {"coulomb_per_adc_sample", plot_options.ChargeScale()},
            {"digitizer_full_scale_v", plot_options.full_scale_v},
            {"digitizer_sampling_rate_gsps", plot_options.sampling_rate_gsps},
            {"digitizer_impedance_ohm", plot_options.impedance_ohm},
            {"plot_selection", "W=0 and sum hidden; W labels are total plate counts"}, {"condition_groups", conditions_by_id},
            {"input_files", Json::array()}, {"command", Json::array()},
            {"statistics", { {"stddev_population", "sqrt(sum((Q-mean)^2)/N)"},
                {"sample_stddev", "sqrt(sum((Q-mean)^2)/(N-1)); undefined for N<2"},
                {"mean_stderr", "sample_stddev/sqrt(N)"}, {"rms_about_zero", "sqrt(mean(Q^2))"},
                {"quantiles", "linear interpolation at (N-1)*p; p=0.16,0.50,0.84"},
                {"pooling", "pool all events with identical saved conditions, W count, position and energy"} }}
        };
        if(plot_options.response_y_max)
            conditions["response_y_max_front_back_sum"] = *plot_options.response_y_max;
        for(int i = 0; i < argc; ++i) conditions["command"].push_back(argv[i]);
        auto selection_summary = OpenText(output / "selection_summary.csv");
        selection_summary << "run_number,input_entries,selected_entries,rejected_by_position,selected_fraction,input_file\n";
        for(const auto& run : runs){
            selection_summary << Quote(run.number) << ',' << run.input_entries << ',' << run.events.size() << ','
                << run.input_entries - run.events.size() << ','
                << Number(run.input_entries ? static_cast<double>(run.events.size()) / run.input_entries : kNan)
                << ',' << Quote(run.input.string()) << '\n';
        }
        selection_summary.close();
        auto run_summary = OpenText(output / "run_summary.csv");
        run_summary << "condition_id,run_number,energy_GeV,nw,position,channel,";
        WriteStatsHeader(run_summary);
        run_summary << ",response_included,response_note,input_file\n";
        for(const auto& run : runs){
            const bool included = run.setting.has_value() && !run.events.empty();
            const auto note = run.events.empty() ? (run.input_entries == 0 ? "empty_tree" : "no_events_in_central_region") : run.response_note;
            Json record = {{"path", run.input.string()}, {"run_number", run.number}, {"condition_id", run.condition},
                {"saved_metadata", run.metadata}, {"entries", run.events.size()}, {"input_entries", run.input_entries}, {"selected_entries", run.events.size()}, {"rejected_by_position", run.input_entries - run.events.size()}, {"response_included", included}, {"response_note", note}};
            if(run.setting){
                record["energy_GeV"] = run.setting->energy;
                record["nw"] = run.setting->nw;
                record["position"] = run.setting->position;
            }
            conditions["input_files"].push_back(record);
            std::vector<const Event*> events;
            for(const auto& event : run.events) events.push_back(&event);
            for(std::size_t channel = 0; channel < 3; ++channel){
                run_summary << run.condition << ',' << Quote(run.number) << ','
                    << (run.setting ? Number(run.setting->energy) : "nan") << ','
                    << (run.setting ? std::to_string(run.setting->nw) : "nan") << ','
                    << (run.setting ? Number(run.setting->position) : "nan") << ',' << kChannels[channel] << ',';
                WriteStats(run_summary, Summarize(events, channel));
                run_summary << ',' << included << ',' << Quote(note) << ',' << Quote(run.input.string()) << '\n';
            }
        }
        auto summary = OpenText(output / "condition_summary.csv");
        summary << "condition_id,energy_GeV,nw,position,n_runs,channel,";
        WriteStatsHeader(summary);
        summary << ",run_numbers\n";
        for(const auto& [key, group] : groups){
            std::string numbers;
            for(const auto* run : group.runs){if(!numbers.empty()) numbers += ';'; numbers += run->number;}
            for(std::size_t channel = 0; channel < 3; ++channel){
                summary << group.condition << ',' << Number(group.setting.energy) << ',' << group.setting.nw << ','
                        << Number(group.setting.position) << ',' << group.runs.size() << ',' << kChannels[channel] << ',';
                WriteStats(summary, group.stats[channel]);
                summary << ',' << Quote(numbers) << '\n';
            }
        }
        auto fits = OpenText(output / "response_fits.csv");
        fits << "family_id,channel,status,weighting,n_energy_points,slope_charge_per_GeV,intercept_charge,slope_error,intercept_error,covariance,objective,ndf\n";
        auto points = OpenText(output / "response_points.csv");
        points << "family_id,channel,energy_GeV,fit_charge,relative_residual_percent,residual_error_percent,calibrated_stddev_over_E,calibrated_half68_over_E\n";

        gROOT->SetBatch(true);
        gStyle->SetOptStat(0);
        TH1::AddDirectory(false);
        Report report(output);
        for(const auto& run : runs) DrawRun(report, run);
        using FamilyKey = std::tuple<std::string, int, double>;
        std::map<FamilyKey, std::vector<const Group*>> families;
        for(const auto& [key, group] : groups){
            families[{group.condition, group.setting.nw, group.setting.position}].push_back(&group);
        }
        conditions["response_families"] = Json::array();
        for(const auto& [key, family] : families){
            const auto& [condition, nw, position] = key;
            const std::string tag = condition + "_W" + std::to_string(nw) + "_position_" + SafeName(Number(position));
            conditions["response_families"].push_back({{"family_id", tag}, {"condition_id", condition},
                {"nw", nw}, {"position", position}, {"n_energy_points", family.size()}});
            DrawResponse(report, family, fs::path("response") / tag, tag, fits, points);
        }
        run_summary.close();
        summary.close();
        fits.close();
        points.close();
        report.Finish(conditions);
        std::cout << "Complete: " << output << "\nRuns: " << runs.size() << ", response families: " << families.size() << '\n';
        return 0;
    }catch(const std::exception& error){
        std::cerr << "[Error] " << error.what() << '\n';
        return 1;
    }
}
