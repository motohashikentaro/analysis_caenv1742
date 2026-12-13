#include "./../include/alignment_data.h"
#include "./../include/hit_reader.h"
#include "./../include/through_event_extractor.h"
#include "./../include/tracker.h"

#include <filesystem>
#include <iomanip>
#include <iostream>
#include <memory>
#include <sstream>
#include <stdexcept>

#include <TFile.h>
#include <TNamed.h>
#include <TTree.h>

namespace fs = std::filesystem;

int main(int argc, char* argv[]){
    if((argc != 2 && argc != 4) || std::string(argv[1]) == "--help"){
        std::cerr << "Usage: " << argv[0] << " hit_file.root [--pixel-condition Seed3x3ChargeJps2026Alignment]\n"
                  << "Run inside the project. Existing output files are never overwritten.\n";
        return argc == 2 ? 0 : 1;
    }
    try{
        const auto* pixel_condition = &ReconstructionConditions::Shower2HitJps2026Alignment;
        if(argc == 4){
            if(std::string(argv[2]) != "--pixel-condition"
               || std::string(argv[3]) != "Seed3x3ChargeJps2026Alignment"){
                throw std::runtime_error("Unknown pixel condition or option");
            }
            pixel_condition = &ReconstructionConditions::Seed3x3ChargeJps2026Alignment;
        }
        const fs::path input = fs::canonical(argv[1]);
        fs::path project = fs::current_path();
        while(!fs::is_regular_file(project / "include/reconstruction_conditions.h")){
            if(project == project.parent_path()) throw std::runtime_error("Run inside analysis_caenv1742");
            project = project.parent_path();
        }
        // The existing writer uses ../data relative to its working directory.
        fs::create_directories(project / "bin");
        fs::current_path(project / "bin");
        {
            std::unique_ptr<TFile> check(TFile::Open(input.c_str(), "READ"));
            if(!check || check->IsZombie() || !check->Get("tree")){
                throw std::runtime_error("Invalid hit ROOT file: " + input.string());
            }
        }
        HitReader reader(input.c_str());
        const auto& data = reader.GetHitData();
        const auto& strip = ReconstructionConditions::Jps2026AlignmentStrip;
        const auto& pixel = *pixel_condition;
        if(pixel_condition == &ReconstructionConditions::Seed3x3ChargeJps2026Alignment
           && (data.feature_condition_ != "correct_charge"
               || data.tracker_condition_ != "CorrectThresTracker" || data.dut_condition_ != "CorrectThresDut")){
            throw std::runtime_error("Seed3x3 requires correct_charge/CorrectThresTracker-CorrectThresDut hits");
        }
        const fs::path output = project / "data/through_event" / data.feature_condition_
            / (data.tracker_condition_ + "-" + data.dut_condition_)
            / (std::string(strip.name) + "-" + pixel.name)
            / ("through_event_" + data.run_number_ + ".root");
        if(fs::exists(output)) throw std::runtime_error("Output already exists: " + output.string());

        ThroughEventExtractor extractor(reader.GetHitData(), strip, pixel);
        extractor.ThroughEventExtraction();

        // Record numerical calibration, rather than relying only on a condition name.
        const Jps2026AlignmentStripData sa;
        const Jps2026AlignmentDutData da;
        const DetectorsOpticalPosition z;
        std::ostringstream snapshot;
        snapshot << std::setprecision(17)
            << "{\"version\":\"JPS2026\",\"unit\":\"mm\","
            << "\"operation\":\"subtract offset; strip offsets apply to back layers only\","
            << "\"strip\":{\"x\":" << sa.x << ",\"y\":" << sa.y << "},"
            << "\"dut_front\":{\"x\":" << da.front_x << ",\"y\":" << da.front_y << "},"
            << "\"dut_back\":{\"x\":" << da.back_x << ",\"y\":" << da.back_y << "},"
            << "\"z\":{\"frontstrip_x\":" << z.frontstrip_x_z << ",\"frontstrip_y\":" << z.frontstrip_y_z
            << ",\"backstrip_x\":" << z.backstrip_x_z << ",\"backstrip_y\":" << z.backstrip_y_z
            << ",\"dut_front\":" << z.dut_front_z << ",\"dut_back\":" << z.dut_back_z << "}}";
        TFile file(output.c_str(), "UPDATE");
        if(file.IsZombie()) throw std::runtime_error("Cannot record alignment metadata");
        TNamed version("alignment_version", "JPS2026");
        TNamed constants("alignment_constants_mm", snapshot.str().c_str());
        TNamed source("source_hit_file", input.c_str());
        if(version.Write() <= 0 || constants.Write() <= 0 || source.Write() <= 0){
            throw std::runtime_error("Cannot write alignment metadata");
        }
        if(pixel_condition == &ReconstructionConditions::Seed3x3ChargeJps2026Alignment){
            TNamed definition("pixel_reconstruction_definition",
                "{\"leading\":\"maximum charge; ties: smaller digitizer channel\","
                "\"region\":\"abs(dx)<=1 and abs(dy)<=1 in pixel indices\","
                "\"weight\":\"charge\",\"minimum_region_hits\":2,\"missing\":\"no padding or veto\","
                "\"gain_correction\":false,\"invalid_input\":\"reject nonfinite/negative charge, invalid/duplicate pixel\","
                "\"counts_and_total_charge\":\"all selected layer hits, not region hits\"}");
            if(definition.Write() <= 0) throw std::runtime_error("Cannot record pixel definition");
        }
        file.Close();
        std::cout << "Created: " << output << '\n';
        return 0;
    }catch(const std::exception& error){
        std::cerr << "[Error] " << error.what() << '\n';
        return 1;
    }
}
