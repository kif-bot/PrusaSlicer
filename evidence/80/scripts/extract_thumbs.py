import sys,re,base64,os
src,out=sys.argv[1],sys.argv[2]
os.makedirs(out,exist_ok=True)
cur=None;buf=[];n=0
for line in open(src,encoding='utf-8',errors='replace'):
    line=line.rstrip('\n')
    m=re.match(r'; (thumbnail\w*) begin (\d+)x(\d+) \d+',line)
    if m: cur=m;buf=[];continue
    if cur and re.match(r'; thumbnail\w* end',line):
        ext={'thumbnail':'png','thumbnail_QOI':'qoi','thumbnail_JPG':'jpg'}[cur.group(1)]
        p=os.path.join(out,f"{os.path.basename(src)}.{cur.group(2)}x{cur.group(3)}.{ext}")
        open(p,'wb').write(base64.b64decode(''.join(buf)));print(p);cur=None;continue
    if cur: buf.append(line[2:])
