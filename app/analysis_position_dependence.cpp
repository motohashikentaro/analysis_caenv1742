#include "../include/position_resolution_reference.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include <TCanvas.h>
#include <TColor.h>
#include <TGraphErrors.h>
#include <TLegend.h>
#include <TMultiGraph.h>
#include <TROOT.h>
#include <TStyle.h>

namespace fs = std::filesystem;

namespace {

struct Reference {
    double sigma;
    double error;
};

struct Direction {
    std::string side;
    std::string axis;
    Reference reference;
};

struct Point {
    double position;
    double sigma_diff;
    double error;
    std::size_t n_runs;
};

// 同条件のRunについて、分散を重み付き平均する。
struct VarianceAccumulator {
    double sum_weights = 0.0;
    double sum_weighted_variances = 0.0;
    std::size_t n_runs = 0;

    void Add(double sigma, double sigma_error)
    {
        const double variance = sigma * sigma;

        const double variance_error =
            2.0 * sigma * sigma_error;

        const double weight =
            1.0 / (variance_error * variance_error);

        sum_weights += weight;
        sum_weighted_variances += weight * variance;
        ++n_runs;
    }

    double Mean() const
    {
        return sum_weighted_variances / sum_weights;
    }

    double Error() const
    {
        return std::sqrt(1.0 / sum_weights);
    }
};

// 全エネルギー・全positionで共通に使用する基準。
std::array<Direction, 4> kDirections{{
    {"front", "x", {0.385919, 0.030263}},
    {"back",  "x", {0.354746, 0.025924}},
    {"front", "y", {0.375240, 0.029639}},
    {"back",  "y", {0.283033, 0.012860}}
}};

// nw -> positionごとの点
using PointsByPlate =
    std::map<int, std::vector<Point>>;

// energy -> 方向 -> nw -> positionごとの点
using PointsByEnergy =
    std::map<double, std::array<PointsByPlate, 4>>;

// nw -> position -> 分散の集約情報
using AccumulatorsByCondition =
    std::map<int, std::map<double, VarianceAccumulator>>;

// energy -> 方向 -> nw -> position -> 分散の集約情報
using AccumulatorsByEnergy =
    std::map<double, std::array<AccumulatorsByCondition, 4>>;

std::string Trim(const std::string& text)
{
    const auto begin = text.find_first_not_of(" \t\r\n");

    if (begin == std::string::npos) {
        return "";
    }

    const auto end = text.find_last_not_of(" \t\r\n");

    return text.substr(begin, end - begin + 1);
}

// 引用符付きフィールドにも対応。
std::vector<std::string> ParseCsvLine(const std::string& line)
{
    std::vector<std::string> fields;
    std::string field;
    bool quoted = false;

    for (std::size_t i = 0; i < line.size(); ++i) {
        const char c = line[i];

        if (c == '"') {
            if (quoted
                && i + 1 < line.size()
                && line[i + 1] == '"') {
                field += '"';
                ++i;
            }
            else {
                quoted = !quoted;
            }
        }
        else if (c == ',' && !quoted) {
            fields.push_back(Trim(field));
            field.clear();
        }
        else {
            field += c;
        }
    }

    if (quoted) {
        throw std::runtime_error("Unclosed CSV quotation");
    }

    fields.push_back(Trim(field));

    return fields;
}

int PlateColor(int nw)
{
    switch (nw) {
        case 2: return kBlue + 1;
        case 3: return kOrange + 7;
        case 4: return kGreen + 2;
        case 5: return kMagenta + 1;
        case 6: return kRed + 1;
        default: return kBlack;
    }
}

int PlateMarker(int nw)
{
    switch (nw) {
        case 2: return 20;
        case 3: return 21;
        case 4: return 22;
        case 5: return 23;
        case 6: return 33;
        default: return 24;
    }
}

std::string EnergyLabel(double energy)
{
    std::ostringstream stream;
    stream << energy;

    return stream.str();
}

std::string EnergyTag(double energy)
{
    std::string tag = EnergyLabel(energy);

    std::replace(tag.begin(), tag.end(), '.', 'p');

    return tag;
}

PointsByEnergy ReadPoints(const fs::path& path)
{
    std::ifstream input(path);

    if (!input) {
        throw std::runtime_error(
            "Cannot open: " + path.string()
        );
    }

    std::string line;

    if (!std::getline(input, line)) {
        throw std::runtime_error("CSV is empty");
    }

    if (line.compare(0, 3, "\xEF\xBB\xBF") == 0) {
        line.erase(0, 3);
    }

    const auto header = ParseCsvLine(line);

    std::map<std::string, std::size_t> columns;

    for (std::size_t i = 0; i < header.size(); ++i) {
        columns[header[i]] = i;
    }

    const std::array<std::string, 10> required{{
        "run_number",
        "energy",
        "nw",
        "position",
        "side",
        "axis",
        "sigma_mm",
        "sigma_err_mm",
        "fit_status",
        "fit_valid"
    }};

    for (const auto& name : required) {
        if (columns.find(name) == columns.end()) {
            throw std::runtime_error(
                "Missing CSV column: " + name
            );
        }
    }

    AccumulatorsByEnergy accumulators;
    std::size_t line_number = 1;

    while (std::getline(input, line)) {
        ++line_number;

        if (Trim(line).empty()) {
            continue;
        }

        try {
            const auto fields = ParseCsvLine(line);

            if (fields.size() != header.size()) {
                throw std::runtime_error(
                    "Column count does not match header"
                );
            }

            const auto get = [&](const std::string& name)
                -> const std::string& {
                return fields.at(columns.at(name));
            };

            const double position =
                std::stod(get("position"));

            if (!std::isfinite(position)) {
                throw std::runtime_error("Invalid position");
            }

            // positionによる選別は行わない。

            const int run =
                std::stoi(get("run_number"));

            // 基準測定をタングステンありの系列に入れない。
            if (run >= 5434 && run <= 5438) {
                continue;
            }

            const int fit_status =
                std::stoi(get("fit_status"));

            const std::string valid_text =
                get("fit_valid");

            const bool fit_valid =
                valid_text == "1" || valid_text == "true";

            if (fit_status != 0 || !fit_valid) {
                std::cerr
                    << "[Skip] Invalid fit: Run " << run
                    << " " << get("side")
                    << "_" << get("axis") << '\n';

                continue;
            }

            const int nw = std::stoi(get("nw"));

            if (nw <= 0) {
                continue;
            }

            const double energy =
                std::stod(get("energy"));

            const double sigma =
                std::stod(get("sigma_mm"));

            const double sigma_error =
                std::stod(get("sigma_err_mm"));

            if (!std::isfinite(energy)
                || !std::isfinite(sigma)
                || !std::isfinite(sigma_error)
                || energy <= 0.0
                || sigma <= 0.0
                || sigma_error <= 0.0) {
                throw std::runtime_error(
                    "Invalid energy, sigma, or sigma error"
                );
            }

            bool direction_found = false;

            for (std::size_t d = 0; d < kDirections.size(); ++d) {
                const auto& direction = kDirections[d];

                if (get("side") != direction.side
                    || get("axis") != direction.axis) {
                    continue;
                }

                direction_found = true;

                // 同じenergy・方向・nw・positionで集約。
                // 基準との差は平均後に取る。
                accumulators[energy][d][nw][position].Add(
                    sigma,
                    sigma_error
                );

                break;
            }

            if (!direction_found) {
                throw std::runtime_error(
                    "Unknown side/axis: "
                    + get("side") + "_" + get("axis")
                );
            }
        }
        catch (const std::exception& error) {
            throw std::runtime_error(
                "CSV line " + std::to_string(line_number)
                + ": " + error.what()
            );
        }
    }

    PointsByEnergy points;

    for (const auto& [energy, direction_groups] : accumulators) {
        for (std::size_t d = 0; d < kDirections.size(); ++d) {
            const auto& direction = kDirections[d];
            const auto& reference = direction.reference;

            const double reference_variance =
                reference.sigma * reference.sigma;

            const double reference_variance_error =
                2.0 * reference.sigma * reference.error;

            for (const auto& [nw, position_groups]
                 : direction_groups[d]) {
                for (const auto& [position, accumulator]
                     : position_groups) {
                    const double mean_variance =
                        accumulator.Mean();

                    const double mean_variance_error =
                        accumulator.Error();

                    const double variance_difference =
                        mean_variance - reference_variance;

                    if (variance_difference <= 0.0) {
                        std::cerr
                            << "[Skip] Non-positive mean variance difference: "
                            << direction.side << "_" << direction.axis
                            << ", energy=" << energy
                            << ", nw=" << nw
                            << ", position=" << position
                            << ", n_runs=" << accumulator.n_runs
                            << '\n';

                        continue;
                    }

                    const double sigma_diff =
                        std::sqrt(variance_difference);

                    // 共通の基準誤差は平均後に一度だけ加える。
                    const double error =
                        std::hypot(
                            mean_variance_error,
                            reference_variance_error
                        ) / (2.0 * sigma_diff);

                    points[energy][d][nw].push_back({
                        position,
                        sigma_diff,
                        error,
                        accumulator.n_runs
                    });

                    std::cout
                        << direction.side << "_" << direction.axis
                        << ", energy=" << energy
                        << ", nw=" << nw
                        << ", position=" << position
                        << ", n_runs=" << accumulator.n_runs
                        << ", sigma_diff=" << sigma_diff
                        << " +/- " << error
                        << " mm\n";
                }
            }
        }
    }

    return points;
}

void DrawEnergy(
    double energy,
    std::array<PointsByPlate, 4>& direction_points,
    const fs::path& output_dir
)
{
    const std::string energy_label = EnergyLabel(energy);
    const std::string energy_tag = EnergyTag(energy);

    double max_sigma_diff = 0.0;

    for (const auto& points_by_plate : direction_points) {
        for (const auto& [nw, values] : points_by_plate) {
            for (const auto& point : values) {
                max_sigma_diff =
                    std::max(max_sigma_diff, point.sigma_diff);
            }
        }
    }

    // 各エネルギーの全padで同じ縦軸範囲を使う。
    // 誤差棒は上限に含めない。
    const double y_max = 1.1 * max_sigma_diff;

    std::array<std::unique_ptr<TMultiGraph>, 4> multigraphs;
    std::array<std::unique_ptr<TLegend>, 4> legends;

    // 描画対象より先にキャンバスを破棄する宣言順。
    TCanvas canvas(
        ("position_dependence_" + energy_tag).c_str(),
        "Position dependence",
        1400,
        1000
    );

    canvas.Divide(2, 2);

    for (std::size_t d = 0; d < kDirections.size(); ++d) {
        canvas.cd(d + 1);

        const auto& direction = kDirections[d];

        multigraphs[d] =
            std::make_unique<TMultiGraph>();

        const std::string title =
            direction.side + " " + direction.axis
            + " (" + energy_label + " GeV)"
            + ";Position"
            + ";#sqrt{#sigma_{W}^{2}-#sigma_{0}^{2}} [mm]";

        multigraphs[d]->SetTitle(title.c_str());
        multigraphs[d]->SetMinimum(0.0);
        multigraphs[d]->SetMaximum(y_max);

        legends[d] = std::make_unique<TLegend>(
            0.68, 0.66, 0.88, 0.88
        );

        legends[d]->SetBorderSize(0);
        legends[d]->SetFillStyle(0);

        for (auto& [nw, values] : direction_points[d]) {
            std::stable_sort(
                values.begin(),
                values.end(),
                [](const Point& a, const Point& b) {
                    return a.position < b.position;
                }
            );

            auto graph =
                std::make_unique<TGraphErrors>();

            const std::string name =
                "graph_" + direction.side
                + "_" + direction.axis
                + "_energy_" + energy_tag
                + "_nw" + std::to_string(nw);

            graph->SetName(name.c_str());
            graph->SetMarkerColor(PlateColor(nw));
            graph->SetLineColor(PlateColor(nw));
            graph->SetMarkerStyle(PlateMarker(nw));
            graph->SetMarkerSize(1.0);

            for (std::size_t i = 0; i < values.size(); ++i) {
                graph->SetPoint(
                    static_cast<int>(i),
                    values[i].position,
                    values[i].sigma_diff
                );

                graph->SetPointError(
                    static_cast<int>(i),
                    0.0,
                    values[i].error
                );
            }

            const std::string label =
                "W plates: " + std::to_string(nw);

            legends[d]->AddEntry(
                graph.get(),
                label.c_str(),
                "pe"
            );

            // TMultiGraphがグラフを所有する。
            // 線で結ばず、点と誤差棒を描く。
            multigraphs[d]->Add(graph.release(), "P");

            std::cout
                << direction.side << "_" << direction.axis
                << ", energy=" << energy
                << ", nw=" << nw
                << ": " << values.size() << " points\n";
        }

        if (!direction_points[d].empty()) {
            multigraphs[d]->Draw("AP");
            legends[d]->Draw();
        }
    }

    const std::string basename =
        "position_dependence_energy_" + energy_tag + "GeV";

    canvas.SaveAs(
        (output_dir / (basename + ".png")).string().c_str()
    );

    canvas.SaveAs(
        (output_dir / (basename + ".pdf")).string().c_str()
    );

    canvas.Clear();
}

} // namespace

int main(int argc, char* argv[])
{
    if (argc < 2 || argc > 5) {
        std::cerr
            << "Usage: " << argv[0]
            << " fit_results.csv [output_directory] [--reference-fit single_fit.txt]\n";

        return 1;
    }

    try {
        const auto options = ParseResolutionAnalysisOptions(argc, argv, "position");
        const fs::path input_path = options.input;
        const fs::path output_dir = options.output;
        LoadPositionResolutionReference(options.reference_fit, kDirections);
        if(!options.reference_fit.empty()) std::cout << std::setprecision(17);

        auto points = ReadPoints(input_path);

        if (points.empty()) {
            throw std::runtime_error("No valid points");
        }

        fs::create_directories(output_dir);
        SavePositionResolutionReference(options, kDirections);

        gROOT->SetBatch(true);
        gStyle->SetOptStat(0);

        // エネルギーごとに別の図を保存する。
        for (auto& [energy, direction_points] : points) {
            DrawEnergy(
                energy,
                direction_points,
                output_dir
            );
        }

        return 0;
    }
    catch (const std::exception& error) {
        std::cerr
            << "[Error] " << error.what() << '\n';

        return 1;
    }
}
