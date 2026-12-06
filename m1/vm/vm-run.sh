cd ~
./vm-build.sh "$@" 2>&1 | grep -E "error|\*\*\*|^ +(LD|CC|C\+\+|MIG|GENERATE|INSTALL)" | grep -v "warning" > ~/build.log
echo FINISHED >> ~/build.log
