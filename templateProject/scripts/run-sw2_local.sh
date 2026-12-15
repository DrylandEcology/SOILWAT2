#!/bin/sh

if [ ! -d "../logs" ]; then
    mkdir ../logs
fi

# Run project with nc-based SOILWAT2
date

../SOILWAT2 -d ../ -f files.txt \
    > ../logs/$(date +%Y%m%d-%H%M%S)_log-sw2_local.txt 2>&1
swStatus=$?

# Exit status of SOILWAT2: 0, complete; 3, stopped on request (run again to
# continue); otherwise, error (check the logs)
echo "SOILWAT2 exit status: ${swStatus}"

./progressTally.sh

date
echo "End of file."
