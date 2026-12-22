W="$(cd "$(dirname "$0")" && pwd)"; cd $W; n(){ unshare -n python3 lo.py "$2" > log/$1 2>&1 & }
n layout "timeout 60 python3 layout.py"; n ptest "timeout 100 python3 ptest.py"; n learn "timeout 100 python3 learn.py"; n ui "sed 's#/tmp/ui.js#$W/ui11.js#' /tmp/ui.sh | bash"
n look "rm -rf /tmp/hlk; mkdir /tmp/hlk; (HOME=/tmp/hlk CHURCHMIX_FAKE=$W/band.f32 timeout 80 /tmp/churchmix &); sleep 1.5; timeout 70 node look2.js $W; curl -s -H 'X-ChurchMix: 1' -d '' 127.0.0.1:8032/quit"
wait; for t in layout ptest learn; do echo "$t PASS $(grep -c PASS log/$t)"; done; cat log/look; grep -n "FAIL\|Error\|Traceback\|ERR\|errors" log/{layout,ptest,learn,ui} | cut -c1-500
