#include <TFile.h>
#include <TTree.h>
#include <TBranch.h>
#include <TString.h>

#include <iostream>

int main(int argc, char* argv[]) {

    if (argc != 2) {
        std::cerr << "Usage: waveform_hash <root_file>\n";
        return 1;
    }

    TFile file(argv[1], "READ");

    if (file.IsZombie()) {
        std::cerr << "Failed to open file\n";
        return 1;
    }

    TTree* tree = nullptr;
    file.GetObject("tree", tree);

    if (!tree) {
        std::cerr << "TTree not found\n";
        return 1;
    }

    if (tree->GetListOfBranches()->GetEntries() != 65) {
        std::cerr << "Unexpected branch count\n";
        return 1;
    }

    Long64_t ev_id;
    Float_t amp[2][32][1024];

    TBranch* branches[65] = {};
    int idx = 0;

    if (tree->SetBranchAddress(
            "ev_id", &ev_id, &branches[idx++]) != 0) {
        return 1;
    }

    for (int b = 0; b < 2; ++b) {
        for (int ch = 0; ch < 32; ++ch) {

            TString name = Form("amp_b%d_ch%02d", b, ch);

            if (tree->SetBranchAddress(
                    name.Data(), amp[b][ch],
                    &branches[idx++]) != 0) {

                std::cerr << "Invalid branch: " << name << "\n";
                return 1;
            }
        }
    }

    const Long64_t nentries = tree->GetEntries();

    for (auto* branch : branches) {
        if (!branch || branch->GetEntries() != nentries) {
            std::cerr << "Invalid branch entries\n";
            return 1;
        }
    }

    std::cerr << "Entries: " << nentries << "\n";

    for (Long64_t i = 0; i < nentries; ++i) {

        for (auto* branch : branches) {
            if (branch->GetEntry(i) <= 0) {
                std::cerr << "Read error: " << i << "\n";
                return 1;
            }
        }

        std::cout.write(
            reinterpret_cast<const char*>(&ev_id),
            sizeof(ev_id)
        );

        std::cout.write(
            reinterpret_cast<const char*>(amp),
            sizeof(amp)
        );

        if (!std::cout) {
            return 1;
        }
    }

    std::cout.flush();

    return std::cout ? 0 : 1;
}
