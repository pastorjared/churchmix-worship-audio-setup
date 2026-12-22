W="$(cd "$(dirname "$0")" && pwd)"; cd $W; n(){ unshare -n python3 lo.py "$2" > log/$1 2>&1 & }
j(){ n $1 "rm -rf /tmp/h$1; mkdir /tmp/h$1; (HOME=/tmp/h$1 CHURCHMIX_FAKE=$W/fake.f32 timeout 85 /tmp/churchmix &); sleep 1.5; timeout 80 node $2 $W; curl -s -H 'X-ChurchMix: 1' -d '' 127.0.0.1:8032/quit"; }
n layout "timeout 60 python3 layout.py"; n board "timeout 100 python3 board11.py"; n ptest "timeout 100 python3 ptest.py"; n clock "timeout 100 python3 clock.py"; j live live11.js; j sch sch11.js; n clip "timeout 115 python3 cliptest.py"
wait; for t in layout board ptest clock live sch clip; do echo "$t PASS $(grep -c PASS log/$t)"; done; grep -n "FAIL\|Error\|Traceback\|ERR" log/{layout,board,ptest,clock,live,sch,clip} | cut -c1-600; cat log/clip
