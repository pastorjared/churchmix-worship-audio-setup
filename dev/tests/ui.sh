cd ../../src && python3 -c "
import json
u=open('ui.html').read()
open('ui.h','w').write('#pragma once\nstatic const char UI_HTML[] =\n'+''.join('  '+json.dumps(u[i:i+1500]).replace('??','?\\\\\\\\?')+'\n' for i in range(0,len(u),1500))+';\n')"
grep -c '?\\\\?' ui.h; bash /tmp/build.sh
W="$(cd "$(dirname "$0")" && pwd)"; rm -rf /tmp/h; mkdir /tmp/h; (python3 /tmp/x32.py &); (HOME=/tmp/h CHURCHMIX_FAKE=$W/fake.f32 timeout 60 /tmp/churchmix &); sleep 1; timeout 45 node /tmp/ui.js $W; curl -s -H 'X-ChurchMix: 1' -d '' http://127.0.0.1:8032/quit
