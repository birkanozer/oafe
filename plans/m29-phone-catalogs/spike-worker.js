// Throwaway spike: builds stars.bin + stars.ids from VizieR queries, as make_catalog.py does (VT 12, epoch 2027.0).
const BASE="https://vizier.cfa.harvard.edu/viz-bin/asu-tsv?", MAX=12, BAND=2;
const COLS=["TYC1","TYC2","TYC3","RAmdeg","DEmdeg","pmRA","pmDE","BTmag","VTmag","RA(ICRS)","DE(ICRS)"];
const q=(src,cols,cond)=>BASE+"-source=I/259/"+src+cols.map(c=>"&-out="+encodeURIComponent(c)).join("")+cond+"&-out.max=unlimited";
const jobs=[]; const main=COLS.slice(0,9);
for(let a=1;a<=9537;a+=300) jobs.push({k:"m"+a,kind:0,u:q("tyc2",main,"&TYC1="+a+".."+Math.min(9537,a+299)+"&VTmag="+encodeURIComponent("<=12"))});
jobs.push({k:"blank",kind:0,u:q("tyc2",main,"&VTmag="+encodeURIComponent("="))});       // no VT: BT decides
jobs.push({k:"x",kind:1,u:q("tyc2",COLS,"&pflag=X")});                                   // no mean position: the observed one
jobs.push({k:"suppl",kind:2,u:q("suppl_1",["TYC1","TYC2","TYC3","RA(ICRS)","DE(ICRS)","pmRA","pmDE","BTmag","VTmag"],"")});
const rad=Math.PI/180, bands=[]; let ntiles=0;
for(let b=0;b<90;b++){const d0=-90+b*BAND,d1=d0+BAND,e=d0*d1>0?Math.min(Math.abs(d0),Math.abs(d1)):0;
  const n=Math.max(1,Math.ceil(360*Math.cos(e*rad)/BAND)); bands.push([ntiles,n]); ntiles+=n;}
const even=v=>{const f=Math.floor(v),d=v-f;return d<.5?f:d>.5?f+1:f%2?f+1:f};            // Python's round
const num=s=>{s=s.trim();return s?+s:null}, clamp=(v,a,b)=>Math.max(a,Math.min(b,v));
function parse(text,kind){
  const buf=new DataView(new ArrayBuffer(16*(text.length/40|0)+16)); let n=0,rows=0,at=0,cols=kind===1?11:9;
  while(at<text.length){let e=text.indexOf("\n",at); if(e<0)e=text.length; const l=text.slice(at,e); at=e+1;
    if(l.charCodeAt(0)===35)continue; const p=l.split("\t"); if(p.length!==cols||!/^ *\d+ *$/.test(p[0]))continue; rows++;
    let ra,dec,yr,bt=num(p[7]),vt=num(p[8]);
    if(kind===2){ra=num(p[3]);dec=num(p[4]);yr=2027-1991.25}
    else if(kind===1){ra=num(p[9]);dec=num(p[10]);yr=0}
    else{ra=num(p[3]);dec=num(p[4]);yr=27; if(ra===null)continue}
    const pa=num(p[5])||0,pd=num(p[6])||0,mag=vt!==null?vt:bt; if(mag===null||mag>MAX||ra===null)continue;
    const dec2=clamp(dec+pd*yr/3.6e6,-90,90),c=Math.cos(dec*rad); let r2=(ra+(c>1e-6?pa*yr/3.6e6/c:0))%360; if(r2<0)r2+=360;
    const b=Math.min(89,Math.trunc((dec2+90)/BAND)),[first,cells]=bands[b],w=360/cells,r=Math.min(cells-1,Math.trunc(r2/w));
    const o=16*n++; buf.setUint32(o,first+r,true); buf.setInt16(o+4,even(mag*1000),true);
    buf.setUint16(o+6,clamp(even((r2-r*w)/w*65535),0,65535),true); buf.setUint16(o+8,clamp(even((dec2-(-90+b*BAND))/BAND*65535),0,65535),true);
    buf.setInt16(o+10,bt!==null&&vt!==null?clamp(even((bt-vt)*1000),-32767,32767):-32768,true);
    buf.setUint32(o+12,(+p[0]<<17|+p[1]<<3|+p[2])>>>0,true);}
  return {rows,rec:buf.buffer.slice(0,16*n)};}
function assemble(parts){
  let n=0; for(const p of parts)n+=p.byteLength/16;
  const all=new Uint8Array(16*n); let o=0; for(const p of parts){all.set(new Uint8Array(p),o);o+=p.byteLength} parts.length=0;
  const v=new DataView(all.buffer), start=new Uint32Array(ntiles+1);
  for(let i=0;i<n;i++)start[v.getUint32(16*i,true)+1]++; for(let t=0;t<ntiles;t++)start[t+1]+=start[t];
  const pos=start.slice(), idx=new Uint32Array(n); for(let i=0;i<n;i++)idx[pos[v.getUint32(16*i,true)]++]=i;
  const cmp=(a,b)=>v.getInt16(16*a+4,true)-v.getInt16(16*b+4,true)||v.getUint16(16*a+6,true)-v.getUint16(16*b+6,true)||
    v.getUint16(16*a+8,true)-v.getUint16(16*b+8,true)||v.getInt16(16*a+10,true)-v.getInt16(16*b+10,true)||v.getUint32(16*a+12,true)-v.getUint32(16*b+12,true);
  for(let t=0;t<ntiles;t++)idx.subarray(start[t],start[t+1]).sort(cmp);
  const head=64+8*90+4*(ntiles+1), bin=new Uint8Array(head+8*n), ids=new Uint8Array(16+4*n), d=new DataView(bin.buffer), e=new DataView(ids.buffer);
  const str=(a,s,at)=>{for(let i=0;i<s.length;i++)a[at+i]=s.charCodeAt(i)};
  str(bin,"OAESTAR1",0); [1,n,90,ntiles].forEach((x,i)=>d.setUint32(8+4*i,x,true)); d.setFloat32(24,BAND,true); d.setFloat32(28,MAX,true); str(bin,"Tycho-2 (Hog+ 2000), CDS I/259",32);
  bands.forEach(([a,b],i)=>{d.setUint32(64+8*i,a,true);d.setUint32(68+8*i,b,true)}); start.forEach((s,i)=>d.setUint32(784+4*i,s,true));
  str(ids,"OAETYCID",0); e.setUint32(8,1,true); e.setUint32(12,n,true);
  for(let i=0;i<n;i++){const s=16*idx[i],a=head+8*i; d.setUint16(a,v.getUint16(s+6,true),true); d.setUint16(a+2,v.getUint16(s+8,true),true);
    d.setInt16(a+4,v.getInt16(s+4,true),true); d.setInt16(a+6,v.getInt16(s+10,true),true); e.setUint32(16+4*i,v.getUint32(s+12,true),true);}
  return {n,bin,ids};}
const sha=async a=>[...new Uint8Array(await crypto.subtle.digest("SHA-256",a))].map(b=>b.toString(16).padStart(2,"0")).join("");
if(typeof module!=="undefined")module.exports={jobs,parse,assemble,sha};
else{
  const p=r=>new Promise((a,b)=>{r.onsuccess=()=>a(r.result);r.onerror=()=>b(r.error)});
  onmessage=async()=>{const t0=performance.now(); try{
    const o=indexedDB.open("m29",1); o.onupgradeneeded=()=>o.result.createObjectStore("p"); const db=await p(o);
    const st=m=>db.transaction("p",m).objectStore("p"), have=new Set(await p(st("readonly").getAllKeys()));
    let bytes=0,rows=0,parseMs=0,maxParse=0,retries=0,done=0; const todo=jobs.filter(j=>!have.has(j.k)), resumed=done=have.size;
    const one=async()=>{for(let j;(j=todo.shift());){for(let a=0;;a++){try{
        const c=new AbortController(),tm=setTimeout(()=>c.abort(),120000);
        let text; try{const r=await fetch(j.u,{signal:c.signal}); if(!r.ok)throw new Error("HTTP "+r.status); text=await r.text()}finally{clearTimeout(tm)}
        const t=performance.now(),x=parse(text,j.kind),ms=performance.now()-t; if(!x.rows)throw new Error("no rows in "+j.k);
        bytes+=text.length;rows+=x.rows;parseMs+=ms;maxParse=Math.max(maxParse,ms); await p(st("readwrite").put(x.rec,j.k)); break;
      }catch(e){retries++; postMessage({note:j.k+" "+e.message}); if(a>=5)throw e; await new Promise(r=>setTimeout(r,2000*(a+1)))}}
      done++; postMessage({done,of:jobs.length,mb:bytes/1e6,s:(performance.now()-t0)/1000});}};
    await Promise.all([one(),one(),one()]); const dl=performance.now()-t0;
    postMessage({stage:"assembling"}); const t1=performance.now(), parts=[]; for(const j of jobs)parts.push(await p(st("readonly").get(j.k)));
    const r=assemble(parts), asm=performance.now()-t1, res={stars:r.n,binBytes:r.bin.length,idsBytes:r.ids.length,binSha:await sha(r.bin),idsSha:await sha(r.ids),
      resumedParts:resumed,retries,mb:+(bytes/1e6).toFixed(1),rows,downloadS:+(dl/1000).toFixed(1),parseS:+(parseMs/1000).toFixed(1),maxParseMs:Math.round(maxParse),assembleS:+(asm/1000).toFixed(1),totalS:+((performance.now()-t0)/1000).toFixed(1)};
    await p(st("readwrite").clear()); postMessage({result:res});
  }catch(e){postMessage({error:(e.name||"")+" "+e.message})}};
}
