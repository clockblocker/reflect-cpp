#!/usr/bin/env python3
"""Build a self-contained HTML comparison from one or more run directories."""
import argparse
import json
from pathlib import Path


def load(directory):
    groups = {}
    for file in ("results.jsonl", "classification.jsonl"):
        path = directory / file
        if not path.exists():
            continue
        for line in path.read_text().splitlines():
            r = json.loads(line)
            key = (r["case"], r["requested_rows"], r["sha256"])
            group = groups.setdefault(key, dict(case=r["case"], rows=r["rows"], size=r["bytes"],
                                                source=directory.name, typed=[]))
            if file == "classification.jsonl":
                group["scan"] = r["medians"]
                group["isa"] = r["raw"][0]["cpu"]
                group["device"] = r["device"].split(" driver=")[0].strip()
            else:
                test = dict(engine=r["engine"], status=r["status"])
                if r["status"] == "ok":
                    test.update(ms=r["median_ms"], mad=r["mad_ms"], n=len(r["raw"]["samples_ns"]))
                    stages = r["raw"].get("stages_ns", {})
                    if all(k in stages for k in ("h2d", "kernel", "d2h", "host_remaining")):
                        times = r["raw"]["samples_ns"]
                        index = sorted(range(len(times)), key=times.__getitem__)[len(times)//2]
                        test["detail"] = [stages[k][index] / 1e6 for k in
                                          ("h2d", "kernel", "d2h", "host_remaining")]
                group["typed"].append(test)
    return list(groups.values())


PAGE = """<!doctype html>
<html lang="en"><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">
<title>JSON throughput experiments</title>
<style>
body{font:14px/1.45 var(--font-sans,system-ui);color:var(--foreground,inherit);margin:0 auto;max-width:780px;font-variant-numeric:tabular-nums}
select{max-width:100%;font:inherit;border:1px solid var(--border,#999);background:var(--card,Canvas);color:inherit;border-radius:6px;padding:5px}
h3{font-size:15px;margin:17px 0 3px}p{margin:5px 0;color:var(--muted-foreground,#78818b);font-size:12px}
.row{display:grid;grid-template-columns: minmax(100px,28%) minmax(40px,1fr) 83px;gap:8px;align-items:center;margin:6px 0}
.row span{overflow-wrap:anywhere} b{text-align:right;font-size:13px;font-weight:550}
i{border-radius:3px;height:10px;display:block;background:var(--chart-1,#3776df)}
.gpu i{background:var(--chart-2,#0ba58f)}.track{background:var(--secondary,#80808018);border-radius:3px}
</style>
<label>Input &nbsp;<select id="inputs"></select></label>
<section id="plot" aria-live="polite"></section>
<script>
const data=DATA_HERE;
const select=document.getElementById('inputs'),plot=document.getElementById('plot');
const names={geojson:'Canada GeoJSON',simulation:'Simulation',ml:'ML tokens',logs:'Event logs',market:'Market ticks',pairs:'Fixed-width coordinates'};
const labels={'v3-1':'V3 · 1 CPU','v3-2':'V3 · 2 CPUs',simd:'CPU SIMD',cuda:'CUDA + CPU'};
function add(tag,text,parent=plot){const node=document.createElement(tag);node.textContent=text;parent.append(node);return node}
function bars(values){
 const max=Math.max(...values.map(t=>t[1]));
 for(const [name,time,gpu] of values){
  const row=add('div','');row.className='row'+(gpu?' gpu':'');
  add('span',name,row);const track=add('div','',row);track.className='track';
  add('i','',track).style.width=(100*time/max)+'%';
  add('b',time.toFixed(time<0.01?5:3)+' ms',row);
 }
}
for(const [i,d] of data.entries()){
 add('option',names[d.case]+' · '+d.rows.toLocaleString('en-US')+' rows · '+d.source,select).value=i;
}
function render(){
 const d=data[select.value];plot.replaceChildren();
 const ok=d.typed.filter(t=>t.status==='ok'),skips=d.typed.filter(t=>t.status!=='ok');
 add('p',(d.size/1e6).toFixed(2)+' MB input'+(d.device?' · '+d.device:'')+' · Lower is faster. Each section has its own scale.');
 if(ok.length){
  add('h3','Typed read into owned host memory');
  add('p','Median of '+ok[0].n+' rounds with transfers included. File I/O and setup excluded.');
  bars(ok.map(t=>[labels[t.engine]||t.engine,t.ms,t.engine==='cuda']));
  add('p','Median absolute deviation in ms · '+ok.map(t=>t.engine+' '+t.mad.toFixed(4)).join('  ·  '));
  if(d.case==='pairs')add('p','SIMD and CUDA require the exact 24-byte row layout. V3 reads general JSON.');
 }
 if(skips.length)add('p','Unsupported typed runs · '+skips.map(t=>t.engine).join(', '));
 for(const t of ok.filter(t=>t.detail)){
  add('h3',t.engine+' · Breakdown of the middle timed sample');
  bars(['Upload','Launch + sync','Download','Other host work'].map((name,i)=>[name,t.detail[i],true]));
 }
 if(d.scan){
  add('h3','Byte classification only');
  add('p','Punctuation, quotes and backslashes. No syntax validation or decoded values.');
  bars([['CPU '+d.isa.toUpperCase(),d.scan.cpu_ns/1e6,false],['GPU + copies',d.scan.gpu_ns/1e6,true]]);
 }
}
select.onchange=render;render();
</script></html>"""


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("runs", type=Path, nargs="+")
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    data = [group for folder in args.runs for group in load(folder)]
    if not data:
        parser.error("no timed results")
    data.sort(key=lambda d: (d["case"] != "pairs", -d["rows"], d["case"]))
    with args.out.open("x", encoding="utf-8") as file:
        file.write(PAGE.replace("DATA_HERE", json.dumps(data).replace("<", r"\u003c")))
