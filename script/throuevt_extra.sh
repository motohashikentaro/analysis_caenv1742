#!/bin/bash

for file in /home/motohashi/work/analysis_caenv1742/data/hit/correct_threshold/CorrectThresTracker-CorrectThresDut/hit_*.root
do
    ../bin/through_event_extractor "$file"

    echo "Through-event extraction completed for $file"
done
