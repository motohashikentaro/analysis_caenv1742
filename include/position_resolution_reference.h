#ifndef POSITION_RESOLUTION_REFERENCE_H
#define POSITION_RESOLUTION_REFERENCE_H

#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

// Optional reference input. Omitting it preserves the legacy fixed constants.
struct ResolutionAnalysisOptions{
    std::filesystem::path input;
    std::filesystem::path output;
    std::filesystem::path reference_fit;
};

inline ResolutionAnalysisOptions ParseResolutionAnalysisOptions(int argc, char* argv[], const std::string& analysis){
    ResolutionAnalysisOptions options;
    std::vector<std::string> positional;
    for(int i = 1; i < argc; ++i){
        const std::string arg = argv[i];
        if(arg == "--reference-fit"){
            if(!options.reference_fit.empty() || i + 1 >= argc) throw std::runtime_error("Invalid --reference-fit");
            options.reference_fit = argv[++i];
        }else if(arg.rfind("--", 0) == 0){
            throw std::runtime_error("Unknown option: " + arg);
        }else{
            positional.push_back(arg);
        }
    }
    if(positional.empty() || positional.size() > 2) throw std::runtime_error("Expected fit_results.csv [output_directory]");
    options.input = positional[0];
    if(positional.size() == 2){
        options.output = positional[1];
    }else{
        const auto fit_dir = options.input.parent_path();
        if(fit_dir.parent_path().filename() != "difference")
            throw std::runtime_error("Use the canonical difference/<fit-key>/fit_results.csv or specify output_directory");
        std::string reference = "legacy_jps2026";
        if(!options.reference_fit.empty()){
            std::ifstream f(options.reference_fit);
            std::string line;
            bool found = false;
            while(std::getline(f, line)){
                if(line.rfind("Pixel_condition = ", 0) == 0){ reference = line.substr(18); found = true; break; }
            }
            if(!found){
                const auto parent = options.reference_fit.parent_path();
                const auto name = parent.filename() == "legacy_jps" ? parent.parent_path().parent_path().filename().string()
                                                                    : parent.filename().string();
                const auto split = name.find('-');
                if(split == std::string::npos) throw std::runtime_error("Reference fit needs Pixel_condition metadata");
                reference = name.substr(split + 1);
            }
        }
        if(reference.empty() || reference.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_") != std::string::npos)
            throw std::runtime_error("Invalid reference condition name");
        options.output = fit_dir.parent_path().parent_path() / ("reference_" + reference) / fit_dir.filename() / analysis;
    }
    return options;
}

inline std::string ReferenceTrim(const std::string& s){
    const auto begin = s.find_first_not_of(" \t\r\n");
    return begin == std::string::npos ? "" : s.substr(begin, s.find_last_not_of(" \t\r\n") - begin + 1);
}

template<typename Directions>
void LoadPositionResolutionReference(const std::filesystem::path& path, Directions& directions){
    if(path.empty()) return;
    std::ifstream input(path);
    if(!input) throw std::runtime_error("Cannot open reference fit: " + path.string());
    struct Fit{
        double sigma = 0.0, error = 0.0;
        bool has_sigma = false, has_status = false, has_valid = false;
    };
    std::map<std::string, Fit> fits;
    std::string section, line;
    while(std::getline(input, line)){
        line = ReferenceTrim(line);
        if(line.size() > 2 && line.front() == '[' && line.back() == ']'){
            section = line.substr(1, line.size() - 2);
            if(!fits.emplace(section, Fit{}).second) throw std::runtime_error("Duplicate reference section: " + section);
            continue;
        }
        const auto eq = line.find('=');
        if(eq == std::string::npos || section.empty()) continue;
        const auto key = ReferenceTrim(line.substr(0, eq));
        const auto value = ReferenceTrim(line.substr(eq + 1));
        auto& f = fits.at(section);
        if(key == "Sigma_single"){
            std::istringstream values(value);
            std::string separator, unit, extra;
            if(f.has_sigma || !(values >> f.sigma >> separator >> f.error >> unit)
               || separator != "+/-" || unit != "mm" || (values >> extra)
               || !std::isfinite(f.sigma) || !std::isfinite(f.error) || f.sigma <= 0 || f.error <= 0){
                throw std::runtime_error("Invalid reference sigma/error: " + section);
            }
            f.has_sigma = true;
        }else if(key == "Fit_status"){
            if(value != "0" || f.has_status) throw std::runtime_error("Failed/duplicate reference fit: " + section);
            f.has_status = true;
        }else if(key == "Fit_valid"){
            if((value != "true" && value != "1") || f.has_valid) throw std::runtime_error("Invalid reference fit: " + section);
            f.has_valid = true;
        }
    }
    if(fits.size() != directions.size()) throw std::runtime_error("Reference must contain exactly four directions");
    for(auto& d: directions){
        const auto name = d.side + "_" + d.axis;
        const auto it = fits.find(name);
        if(it == fits.end() || !it->second.has_sigma || !it->second.has_status || !it->second.has_valid){
            throw std::runtime_error("Incomplete reference fit: " + name);
        }
        d.reference.sigma = it->second.sigma;
        d.reference.error = it->second.error;
    }
}

template<typename Directions>
void SavePositionResolutionReference(const ResolutionAnalysisOptions& options, const Directions& directions){
    if(options.reference_fit.empty()) return;
    std::ofstream out(options.output / "reference_used.csv");
    if(!out) throw std::runtime_error("Cannot record reference");
    out << std::setprecision(17) << "side,axis,sigma_mm,sigma_err_mm,source_file\n";
    std::string source = std::filesystem::canonical(options.reference_fit).string();
    std::string escaped;
    for(char c: source){ if(c == '"') escaped += '"'; escaped += c; }
    for(const auto& d: directions){
        out << d.side << ',' << d.axis << ',' << d.reference.sigma << ',' << d.reference.error
            << ",\"" << escaped << "\"\n";
    }
    out.close();
    if(!out) throw std::runtime_error("Cannot finish reference record");
}

#endif
