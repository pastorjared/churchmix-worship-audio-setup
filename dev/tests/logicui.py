import sys;sys.argv.append('ui');W=sys.argv[3]
sys.argv=[sys.argv[0],sys.argv[1],sys.argv[2],'ui'];exec(open(__file__.replace('logicui','logic')).read())
p=start();logic(faders=REAL);subprocess.run(['node',__file__.replace('.py','.js'),W]);ok('no wrong buttons',not L.bad,L.bad[:3]);post('/quit');p.wait(8)
