#pragma once

#include <array>
#include <cmath>
#include <optional>
#include <stdexcept>
#include <string>

namespace energy_response {

struct PlotOptions {
    std::optional<std::string> metadata;
    double full_scale_v = 1.0;
    double sampling_rate_gsps = 5.0;
    double impedance_ohm = 50.0;

    // Nominal V1742 digitizer-input charge; no amplifier/sensor gain correction.
    double ChargeScale() const {return full_scale_v / 4096.0 / (sampling_rate_gsps * 1.e9) / impedance_ohm;}
    std::optional<std::array<double, 3>> response_y_max;
};

inline PlotOptions ReadPlotOptions(int argc, char* argv[])
{
    PlotOptions options;
    for(int i = 3; i < argc;){
        const std::string argument = argv[i];
        if(argument == "--full-scale-v" || argument == "--sampling-rate-gsps" || argument == "--impedance-ohm"){
            if(i + 1 >= argc) throw std::runtime_error("Missing value for " + argument);
            const std::string text = argv[i + 1];
            std::size_t consumed = 0;
            const double value = std::stod(text, &consumed);
            if(consumed != text.size() || !std::isfinite(value) || value <= 0)
                throw std::runtime_error("Digitizer settings must be finite positive numbers");
            if(argument == "--full-scale-v") options.full_scale_v = value;
            else if(argument == "--sampling-rate-gsps") options.sampling_rate_gsps = value;
            else options.impedance_ohm = value;
            i += 2;
        }else if(argument == "--response-y-max"){

            if(options.response_y_max || i + 3 >= argc)
                throw std::runtime_error("--response-y-max requires front back sum, once only");
            std::array<double, 3> values;
            for(int channel = 0; channel < 3; ++channel){
                const std::string text = argv[i + 1 + channel];
                std::size_t consumed = 0;
                values[channel] = std::stod(text, &consumed);
                if(consumed != text.size() || !std::isfinite(values[channel]) || values[channel] <= 0)
                    throw std::runtime_error("Response axis maxima must be finite positive numbers");
            }
            options.response_y_max = values;
            i += 4;
        }else if(argument.rfind("--", 0) == 0 || options.metadata){
            throw std::runtime_error("Unexpected argument: " + argument);
        }else{
            options.metadata = argument;
            ++i;
        }
    }
    return options;
}

} // namespace energy_response
