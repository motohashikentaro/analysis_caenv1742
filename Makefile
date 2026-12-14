CXX = g++
.DEFAULT_GOAL := all

ROOT_CFLAGS = $(shell root-config --cflags)
ROOT_LIBS = $(shell root-config --libs)
CXXFLAGS = $(ROOT_CFLAGS)

SRC = \
	src/plot_supporter.cpp \
	src/rootfile_reader.cpp \
	src/rootfile_analyzer.cpp \
	src/feature_extractor.cpp \
	src/feature_reader.cpp \
	src/feature_analyzer.cpp \
	src/hit_extractor.cpp \
	src/selection_conditions.cpp \
	src/hit_reader.cpp \
	src/hit_analyzer.cpp \
	src/matched_hit_analyzer.cpp \
	src/tracker.cpp \
	src/through_event_extractor.cpp \
	src/reconstruction_conditions.cpp \
	src/through_event_reader.cpp \
	src/correlation_analyzer.cpp

BIN_DIR = bin
BUILD_DIR = build
RESULT_DIR = result

DIRS = $(BIN_DIR) $(BUILD_DIR) $(RESULT_DIR)

OBJ = \
      $(BUILD_DIR)/plot_supporter.o \
	  $(BUILD_DIR)/rootfile_reader.o \
	  $(BUILD_DIR)/rootfile_analyzer.o \
	  $(BUILD_DIR)/feature_extractor.o \
	  $(BUILD_DIR)/feature_reader.o \
	  $(BUILD_DIR)/feature_analyzer.o \
	  $(BUILD_DIR)/hit_extractor.o \
	  $(BUILD_DIR)/selection_conditions.o \
	  $(BUILD_DIR)/hit_reader.o \
	  $(BUILD_DIR)/hit_analyzer.o \
	  $(BUILD_DIR)/matched_hit_analyzer.o \
	  $(BUILD_DIR)/tracker.o \
	  $(BUILD_DIR)/through_event_extractor.o \
	  $(BUILD_DIR)/reconstruction_conditions.o \
	  $(BUILD_DIR)/through_event_reader.o \
	  $(BUILD_DIR)/correlation_analyzer.o

APPS = \
	   rootfile_merger \
	   feature_extractor \
	   hit_extractor \
	   through_event_extractor \
	   through_event_extractor_jps2026 \
	   waveform_search \
	   feature_summary \
	   hit_summary \
	   correlation_summary \
	   shower_summary \
	   analysis_hitmap_per_event \
	   analysis_-999tot \
	   analysis_nhit_hitfile \
	   analysis_strip_correlation \
	   waveform \
	   analysis_strip_cor_slide \
	   analysis_adc_plot_per_event \
	   analysis_adc_plot_per_ch \
	   analysis_double_gaussian_fit \
	   analysis_nleading \
	   analysis_difference_per_nlead \
	   analysis_double_gaussian_fit_limit \
	   analysis_alignment \
	   analysis_sumcharge \
	   root2pdf \
	   analysis_for_meeting_cor \
	   analysis_for_meeting_dif \
	   analysis_for_meeting_sigma \
	   analysis_allrun_extra_data \
	   analysis_energy_dependence \
	   analysis_tungsten_dependence \
	   analysis_position_dependence

POSITION_APPS = rootfile_merger feature_extractor hit_extractor through_event_extractor_jps2026 analysis_input_info analysis_allrun_extra_data analysis_for_meeting_dif analysis_for_meeting_sigma analysis_energy_dependence analysis_tungsten_dependence analysis_position_dependence
POSITION_TARGETS = $(addprefix $(BIN_DIR)/,$(POSITION_APPS))
# Position reconstruction and fits do not use the summary analyzers. In particular,
# correlation_analyzer requires nlohmann/json.hpp, which is unrelated to this pipeline.
POSITION_OBJ = $(filter-out $(addprefix $(BUILD_DIR)/,rootfile_analyzer.o feature_analyzer.o hit_analyzer.o correlation_analyzer.o),$(OBJ))

position-analysis: dirs $(POSITION_TARGETS)

# Standalone response programs do not link the waveform/position pipeline.
ENERGY_RESPONSE_TARGETS = $(addprefix $(BIN_DIR)/,analysis_energy_resolution analysis_energy_response_central)
energy-response: dirs $(ENERGY_RESPONSE_TARGETS)

$(ENERGY_RESPONSE_TARGETS): $(BIN_DIR)/%: app/%.cpp include/energy_response_plot_options.h | dirs
	$(CXX) $(CPPFLAGS) -Iexternal $(CXXFLAGS) -O2 -Wall -Wextra -MMD -MP -MF $(BUILD_DIR)/$*.app.d $< $(ROOT_LIBS) -o $@

TARGETS = $(addprefix $(BIN_DIR)/,$(APPS))

all: dirs \
	 $(TARGETS)

dirs:
	mkdir -p $(DIRS)

$(OBJ): Makefile | dirs

$(BUILD_DIR)/%.o: src/%.cpp
	$(CXX) $(CXXFLAGS) -MMD -MP -c $< -o $@

$(BUILD_DIR)/reconstruction_conditions.o: include/reconstruction_conditions.h include/alignment_data.h

$(BIN_DIR)/%: app/%.cpp $(OBJ) | dirs
	$(CXX) $(CXXFLAGS) -MMD -MP -MF $(BUILD_DIR)/$*.app.d $(filter %.cpp %.o,$^) $(ROOT_LIBS) -o $@

$(POSITION_TARGETS): $(BIN_DIR)/%: app/%.cpp $(POSITION_OBJ) | dirs
	$(CXX) $(CXXFLAGS) -MMD -MP -MF $(BUILD_DIR)/$*.app.d $(filter %.cpp %.o,$^) $(ROOT_LIBS) -o $@

-include $(wildcard $(BUILD_DIR)/*.d)

$(BIN_DIR)/analysis_for_meeting_dif: | $(BIN_DIR)/analysis_allrun_extra_data

$(addprefix $(BIN_DIR)/,analysis_energy_dependence analysis_tungsten_dependence analysis_position_dependence): include/position_resolution_reference.h

$(BIN_DIR)/test_seed3x3: verification/seed3x3/test_condition.cpp $(BUILD_DIR)/reconstruction_conditions.o | dirs
	$(CXX) $(CXXFLAGS) $^ $(ROOT_LIBS) -o $@

test-seed3x3: $(BIN_DIR)/test_seed3x3
	./$(BIN_DIR)/test_seed3x3

clean:
	rm -rf $(BUILD_DIR)
	rm -f $(TARGETS)

.PHONY: all clean dirs test-seed3x3 position-analysis energy-response
