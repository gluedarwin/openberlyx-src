// OB's bounded page runtime. Layout produces display lists in CSS pixels.
// A new QuickJS runtime and user address space are allocated for each navigation.
(function (html, url, emit, measure, decode, asset, bitmap, link, present) {
  for (let name of ['sourceHTML','pageURL','emit','measure','decode','asset','bitmap','link','present'])
    delete globalThis[name];
  const lower = s => String(s).toLowerCase();
  const decodeText = s => s.replace(/&(#x?[\da-f]+|[a-z][a-z0-9]{1,33});/gi, v => decode(v.slice(1)) || v);
  const voids = new Set('area base br col embed hr img input link meta param source track wbr'.split(' '));
  const hidden = new Set('head title link script style meta svg template noscript base'.split(' '));
  const blocks = new Set(('html body header footer main aside nav section article p div h1 h2 h3 h4 h5 h6 '+
    'pre ul ol li form table tr hr details summary blockquote center figure figcaption address dl dt dd button').split(' '));
  const callbacks = {}, clickable = [], resources = new Map(), images = new Map();
  let nodes=0;
  function matches(n, s) {
    if (!n || !n.tag || !s) return false;
    if (s==='*') return true;
    const m=/^([a-z0-9-]*)(?:#([\w-]+))?(?:\.([\w-]+))?$/i.exec(s);
    return !!m && (!m[1] || lower(m[1])===n.tag) && (!m[2] || n.id===m[2]) &&
           (!m[3] || n.className.split(/\s+/).includes(m[3]));
  }
  function walk(node, fn) {
    const q=[node], seen=new Set();
    while(q.length && seen.size<12000){
      const n=q.pop();
      if(!n || seen.has(n) || !n.tag) continue;
      seen.add(n);
      if(fn(n)) return n;
      for(let i=n.children.length-1;i>=0;i--)q.push(n.children[i]);
    }
    return null;
  }
  class Element {
    constructor(name){
      this.nodeType=1;
      this.tag=lower(name);this.tagName=this.tag.toUpperCase();
      this.localName=this.tag;this.nodeName=this.tagName;
      this.children=[];this.attrs=Object.create(null);this.style=Object.create(null);
    }
    get id(){return this.attrs.id||''} set id(v){this.attrs.id=String(v)}
    get childNodes(){return this.children}
    get firstChild(){return this.children[0]||null}
    get nextSibling(){let a=this.parentNode?.children;return a?.[a.indexOf(this)+1]||null}
    get ownerDocument(){return doc}
    removeAttribute(k){delete this.attrs[lower(k)]}
    removeChild(n){n.remove();return n}
    insertBefore(n,before){
      if(n===before)return n;
      n.remove?.();
      const i=this.children.indexOf(before);
      if(i<0)return this.appendChild(n);
      this.children.splice(i,0,n);n.parentNode=this;return n;
    }
    get className(){return this.attrs.class||''} set className(v){this.attrs.class=String(v)}
    setAttribute(k,v){this.attrs[lower(k)]=String(v)}
    getAttribute(k){return this.attrs[lower(k)]??null}
    get textContent(){return this.children.map(n=>typeof n==='string'?n:n.textContent).join('')}
    set textContent(v){this.children=[String(v)]}
    get innerText(){return this.textContent} set innerText(v){this.textContent=v}
    set innerHTML(v){this.children=[];parse(String(v),this)}
    get innerHTML(){return this.textContent}
    appendChild(n){if(n && n.tag)n.parentNode=this;this.children.push(n);return n}
    append(...arr){for(let n of arr)this.appendChild(n)}
    remove(){if(this.parentNode)this.parentNode.children=this.parentNode.children.filter(n=>n!==this)}
    querySelector(s){return walk(this,n=>matches(n,s))}
    querySelectorAll(s){let a=[];walk(this,n=>{if(matches(n,s))a.push(n)});return a}
    addEventListener(name,fn){this['on'+name]=fn}
  }
  function parse(str,parent){
    const tag= /<!--[\s\S]*?-->|<![^>]*>|<\?[^>]*>|<(script|style)\b([^>]*)>([\s\S]*?)<\/\1\s*>|<(\/?)([\w:-]+)((?:[^>"']|"[^"]*"|'[^']*')*)>|[^<]+|</gi;
    const stack=[parent];
    let m;
    while((m=tag.exec(str)) && ++nodes<14000){
      if(m[0].startsWith('<!') || m[0].startsWith('<?'))continue;
      if(!m[1]&&!m[5]){stack.at(-1).appendChild(decodeText(m[0]));continue}
      const name=lower(m[1]||m[5]).replace(/^xhtml:/,'');
      if(m[4]){
        for(let i=stack.length-1;i>0;i--)if(stack[i].tag===name){stack.length=i;break}
        continue;
      }
      if(name==='body' && stack.at(-1).tag==='head')stack.pop();
      if((name==='p'||name==='li') && stack.at(-1).tag===name && stack.length>1)stack.pop();
      let n=new Element(name),raw=m[2]||m[6]||'';
      for(let a of raw.matchAll(/([:\w-]+)(?:\s*=\s*(?:"([^"]*)"|'([^']*)'|([^\s>]+)))?/g))
        n.setAttribute(a[1],decodeText(a[2]??a[3]??a[4]??''));
      stack.at(-1).appendChild(n);
      if(m[1])n.appendChild(m[3]);
      else if(!voids.has(name)&&!raw.endsWith('/')&&stack.length<64)stack.push(n);
    }
  }
  let doc=new Element('document');
  parse(html,doc);
  doc.body=doc.querySelector('body')||doc;
  doc.documentElement=doc.querySelector('html')||doc;
  doc.getElementById=id=>walk(doc,n=>n.id===id);
  doc.createElement=t=>new Element(t);
  doc.createElementNS=(_,t)=>new Element(t);
  doc.createTextNode=s=>{
    const n=new Element('#text');n.nodeType=3;n.data=String(s);
    Object.defineProperty(n,'textContent',{get(){return this.data},set(v){this.data=String(v)}});
    return n;
  };
  doc.write=s=>parse(String(s),doc.body);
  doc.addEventListener=(k,f)=>(callbacks[k]??=[]).push(f);
  doc.readyState='interactive';
  Object.assign(globalThis,{window:globalThis,self:globalThis,document:doc,location:{href:'https://'+url},
    addEventListener:doc.addEventListener,console:{log(){},warn(){},error(){}},
    setTimeout(f){if(typeof f==='function')(callbacks.load??=[]).push(f);return 1},
    clearTimeout(){},requestAnimationFrame(f){return setTimeout(f,0)}});
  const rules=[], index=new Map();
  function declarations(str){
    let d=Object.create(null);
    for(let p of str.split(';')){
      let k=p.indexOf(':');
      if(k>0)d[lower(p.slice(0,k).trim())]=p.slice(k+1).trim().replace(/\s*!important$/,'');
    }
    return d;
  }
  function css(text){
    if(rules.length>=512)return;
    const blocks=text.slice(0,160000).replace(/\/\*[\s\S]*?\*\//g,'').split('}');
    for(let block of blocks){
      const parts=block.split('{');
      if(parts.length<2)continue;
      const body=parts.pop();
      let values;
      for(let sel of parts.pop().split(',')){
        if(rules.length>=512)return;
        sel=sel.trim();
        if(!sel || sel.includes(':') || sel.includes('@') || sel.length>160)continue;
        const chain=sel.split(/\s+>\s+|\s+/).reverse();
        const ends=chain[0].match(/^([a-z0-9-]*)(#[\w-]+)?(\.[\w-]+)?$/i);
        if(!ends && chain[0]!=='*')continue;
        rules.push({key:ends?(ends[2]||ends[3]||lower(ends[1])):'*',chain,d:values??=declarations(body),
          weight:(sel.includes('#')?100:0)+(sel.includes('.')?10:0)+(sel[0].match(/[a-z]/i)?1:0)});
      }
    }
  }
  function resource(src){
    if(!resources.has(src)) resources.set(src,asset(src)||'');
    return resources.get(src);
  }
  const scripts=[];
  walk(doc,n=>{
    if(n.tag==='style')css(n.textContent);
    if(n.tag==='link'&&n.attrs.rel==='stylesheet'&&n.attrs.href&&n.attrs.media!=='print'&&rules.length<512)
      css(resource(n.attrs.href));
    if(n.tag==='script'&&scripts.length<24 && (!n.attrs.type || /javascript|ecmascript|module|typescript|tsx|jsx/.test(n.attrs.type)))
      scripts.push([n.attrs.src?resource(n.attrs.src):n.textContent,n.attrs.type||'']);
  });
  rules.sort((a,b)=>a.weight-b.weight);
  rules.forEach((r,i)=>{
    r.order=i;
    if(!index.has(r.key))index.set(r.key,[]);
    index.get(r.key).push(r);
  });
  for(let [code,type] of scripts)try{
    if(/typescript|tsx|jsx/.test(type))code=transpile(code,!type.includes('typescript'));
    (0,eval)(code)
  }catch{}
  doc.readyState='complete';
  for(let type of ['DOMContentLoaded','load'])for(let f of (callbacks[type]||[]).slice(0,50))
    try{f.call(window,{type,target:doc})}catch{}
  try{if(typeof window.onload==='function')window.onload()}catch{}
  function style(n,inherited){
    let d=Object.create(null);
    const active=[];
    for(let key of ['*',n.tag,'#'+n.id,...n.className.split(/\s+/).map(k=>'.'+k)])
      if(index.has(key))active.push(...index.get(key));
    for(let r of active.sort((a,b)=>a.order-b.order)){
      if(!matches(n,r.chain[0]))continue;
      let p=n.parentNode,i=1;
      for(;p&&i<r.chain.length;p=p.parentNode)if(matches(p,r.chain[i]))i++;
      if(i===r.chain.length)Object.assign(d,r.d);
    }
    Object.assign(d,declarations(n.attrs.style||''));
    for(let k in n.style)d[k.replace(/[A-Z]/g,x=>'-'+lower(x))]=n.style[k];
    const t=n.tag;
    const fontSize=parseFloat(d['font-size']);
    const font=fontSize>=24||/^h[12]$/.test(t)?3:/^(code|pre|kbd)$/.test(t)?4:
      /^(h[3-6]|strong|b|th|button)$/.test(t)||/bold|[6-9]00/.test(d['font-weight'])?1:
      fontSize<=15?0:inherited.font;
    let align=d['text-align']||n.attrs.align||(t==='center'||t==='button'?'center':inherited.align);
    if(d['justify-content']==='center')align='center';
    const bg=color(d['background-color']||d.background||n.attrs.bgcolor,t==='button'?0xdbeafe:-1);
    const surface=bg<0?(inherited.surface??0xffffff):bg;
    let fg=color(d.color||n.attrs.color,t==='a'?0x2364cf:inherited.fg);
    const light=c=>((c>>16&255)*299+(c>>8&255)*587+(c&255)*114)/1000;
    if(Math.abs(light(fg)-light(surface))<65)
      fg=light(surface)<128?(t==='a'?0xc6e5ff:0xffffff):(t==='a'?0x154891:0x202124);
    return {d,font,align,fg,bg,surface};
  }
  function color(v,fallback){
    if(!v)return fallback;
    v=lower(v);
    let m=v.match(/#([a-f\d]{6}|[a-f\d]{3})\b/);
    if(m)return parseInt(m[1].length===3?m[1].replace(/./g,'$&$&'):m[1],16);
    m=v.match(/rgba?\(\s*(\d+)[, ]+\s*(\d+)[, ]+\s*(\d+)/);
    if(m)return (m[1]<<16)|(m[2]<<8)|+m[3];
    return ({white:0xffffff,black:0,red:0xff0000,green:0x008000,blue:255,navy:128,
        yellow:0xffff00,gray:0x808080,orange:0xffa500,purple:0x800080,teal:0x8080})[v]??fallback;
  }
  function px(v,w,defaultVal=0){
    let n=parseFloat(v);
    if(!Number.isFinite(n))return defaultVal;
    return Math.max(0,Math.min(4096,Math.round(n*(/%$/.test(v)?w/100:/em$/.test(v)?16:
      /vw$/.test(v)?innerWidth/100:/vh$/.test(v)?innerHeight/100:1))));
  }
  let runs=[],space=false,visits=0;
  function render(node,st,x,y,w,action=-1){
    if(++visits>10000||runs.length>=6100)return y;
    let d=st.d,tag=node.tag;
    const margin=(d.margin||'').split(/\s+/),padding=(d.padding||'').split(/\s+/);
    const gap=px(margin[0],w,/^(p|h[1-6]|li|section|article|header|footer)$/.test(tag)?8:0);
    let pad=px(d['padding-left']||padding[3]||padding[1]||padding[0],w,tag==='button'?8:0);
    let width=Math.max(16,Math.min(w,px(d.width,w,w),px(d['max-width'],w,w)));
    if(/auto/.test(d.margin||d['margin-left'])||st.align==='center')x+=Math.floor((w-width)/2);
    y+=px(d['margin-top'],w,gap);
    let start=y;
    let bg=[1,x,y,width,1,st.bg,0,action,''];
    if(st.bg>=0)runs.push(bg);
    pad=Math.min(pad,width/3|0);
    x+=pad;y+=px(d['padding-top']||padding[0],w,pad);w=width-2*pad;
    let line=[],lw=0,lh=0;
    function flush(){
      let dx=st.align==='center'?(w-lw)/2:st.align==='right'||st.align==='end'?w-lw:0;
      for(let r of line){r[1]+=Math.max(0,Math.round(dx));r[2]=y+lh-7;runs.push(r)}
      y+=lh;line=[];lw=lh=0;space=false;
    }
    function text(str,s,id){
      for(let word of str.split(/(\s+)/)){
        if(!word)continue;
        if(/^\s/.test(word)){space=true;if(tag==='pre'&&word.includes('\n'))flush();continue}
        if(line.length+runs.length>=6100)break;
        for(let part of word.match(/.{1,58}/gu)||[]){
          let tw=measure(part,s.font),sw=space&&lw?measure(' ',s.font):0;
          if(lw+sw+tw>w&&lw){flush();sw=0}
          let last=line.at(-1);
          if(last && last[5]===s.fg&&last[6]===s.font&&last[7]===id&&last[8].length+part.length<60){
            last[8]+=(sw?' ':'')+part;last[3]+=tw+sw;
          }else line.push([2,x+lw+sw,0,tw,s.font===3?38:28,s.fg,s.font,id,part]);
          lw+=tw+sw;lh=Math.max(lh,s.font===3?38:28);space=false;
        }
      }
    }
    if(tag==='li'&&d['list-style']!=='none'&&d['list-style-type']!=='none')text('• ',st,action);
    if(tag==='hr'){runs.push([1,x,y+6,w,1,0xb6bbc0,0,-1,'']);y+=14}
    function visit(n,parent,id){
      if(typeof n==='string'){text(n,parent,id);return}
      if(n?.nodeType===3){text(n.data,parent,id);return}
      if(!n || hidden.has(n.tag)||n.attrs.hidden!==undefined||++visits>14000)return;
      let s=style(n,parent);
      if(s.d.display==='none'||s.d.visibility==='hidden')return;
      if(n.tag==='br'){if(!lh)lh=26;flush();return}
      if(n.tag==='a' && n.attrs.href)id=link(n.attrs.href);
      if(n.onclick||n.attrs.onclick){
        id=1000+clickable.length;clickable.push(n);
      }
      if(n.tag==='img'){
        let src=n.attrs.src;
        if(src&&!images.has(src))images.set(src,bitmap(src));
        let im=images.get(src);
        if(!im){text(n.attrs.alt||'',s,id);return}
        flush();
        let a=Math.min(w,px(s.d.width||n.attrs.width,w,im[1])),b=Math.round(a*im[2]/im[1]);
        runs.push([3,x+(s.align==='center'?(w-a)/2:0),y,a,b,im[0],0,id,'']);y+=b;return;
      }
      if((blocks.has(n.tag)&&!/^inline/.test(s.d.display))||(s.d.display==='block'&&tag!=='li')){
        flush();y=render(n,s,x,y,w,id);return;
      }
      for(let c of n.children)visit(c,s,id);
      if(n.tag==='td'||n.tag==='th')space=true;
    }
    for(let child of node.children)visit(child,st,action);
    flush();
    y=Math.max(y+px(d['padding-bottom']||padding[2]||padding[0],w,pad),start+px(d.height,w));
    bg[4]=y-start;
    return y+px(d['margin-bottom'],w,gap);
  }
  for(;;){
    runs=[];visits=0;clickable.length=0;
    let base=style(doc.documentElement,{font:2,fg:0x202124,align:'left'});
    let st=style(doc.body,base);
    if(st.bg<0)st.bg=base.bg;
    let height=render(doc.body,st,16,12,innerWidth-32)+16;
    emit(1,0,0,innerWidth,Math.max(1200,height),st.bg<0?0xffffff:st.bg,0,-1,'');
    for(let run of runs)if(!emit(...run))break;
    let event=present(height);
    if(event<0)break;
    if(event>=10000){globalThis.innerWidth=event-10000;continue}
    const n=clickable[event-1000];
    if(n)try{
      if(typeof n.onclick==='function')n.onclick({type:'click',target:n});
      else Function(n.attrs.onclick).call(n);
    }catch{}
  }
})(sourceHTML,pageURL,emit,measure,decode,asset,bitmap,link,present);
