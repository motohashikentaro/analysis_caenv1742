CXX = crg++

CXXFLAGS = 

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

TARGETS = $(addprefix $(BIN_DIR)/,$(APPS))

all: dirs \
	 $(TARGETS)

dirs:
	mkdir -p $(DIRS)

$(BUILD_DIR)/%.o: src/%.cpp
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD_DIR)/reconstruction_conditions.o: include/reconstruction_conditions.h include/alignment_data.h

$(BIN_DIR)/%: app/%.cpp $(OBJ)
	$(CXX) $(CXXFLAGS) $^ -o $@

clean:
	rm -rf $(BUILD_DIR)
	rm -f $(TARGETS)

.PHONY: all clean dirs
