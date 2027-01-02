const CCLayout=(function(){
 'use strict';
 const MAX_BYTES=64*1024,MAX_DEPTH=16;
 class LayoutError extends Error{constructor(path,message){super(path+': '+message);this.name='LayoutError';this.path=path}}
 const fail=(p,m)=>{throw new LayoutError(p,m)};
 const isObj=v=>v!==null&&typeof v==='object'&&!Array.isArray(v)&&Object.getPrototypeOf(v)===Object.prototype;
 function exact(v,p,required,optional=[]){
   if(!isObj(v))fail(p,'必须是 JSON 对象');
   const allowed=new Set([...required,...optional]);
   for(const k of Object.keys(v))if(!allowed.has(k))fail(p+'.'+k,'未知字段，布局文件不能提供代码、链接或额外属性');
   for(const k of required)if(!Object.hasOwn(v,k))fail(p+'.'+k,'缺少必填项');
   return v;
 }
 function choice(v,p,values){if(typeof v!=='string'||!values.includes(v))fail(p,'值必须为 '+values.join(' / '));return v}
 function number(v,p,lo,hi){if(typeof v!=='number'||!Number.isFinite(v)||!Number.isInteger(v)||v<lo||v>hi)fail(p,lo+'–'+hi+' 范围内的整数');return v}
 function bool(v,p){if(typeof v!=='boolean')fail(p,'必须为布尔值');return v}
 function text(v,p,max,allowEmpty=false){
   if(typeof v!=='string'||v.length>max||(!allowEmpty&&!v.trim()))fail(p,'文本长度不合法');
   if(/[<>\x00-\x1f\x7f\u202a-\u202e\u2066-\u2069]/u.test(v)||
      /(?:https?:\/\/|file\s*:|javascript\s*:|data\s*:|blob\s*:|url\s*\(|@import|\bon\w+\s*=)/i.test(v))fail(p,'只能使用普通文本，不允许链接、代码或标记');
   return v
 }
 function list(v,p,values,min,max,needed=[]){
   if(!Array.isArray(v)||v.length<min||v.length>max)fail(p,'列表长度不合法');
   const seen=new Set();
   for(const x of v){choice(x,p,values);if(seen.has(x))fail(p,'不允许重复组件');seen.add(x)}
   for(const x of needed)if(!seen.has(x))fail(p,'必须保留 '+x);
   return v
 }
 function hex(v,p){if(typeof v!=='string'||!/^#[0-9a-f]{6}$/i.test(v))fail(p,'仅支持六位 HEX 色值');return v}
 function luminance(v){
   const q=[1,3,5].map(i=>parseInt(v.slice(i,i+2),16)/255).map(x=>x<=.04045?x/12.92:((x+.055)/1.055)**2.4);
   return .2126*q[0]+.7152*q[1]+.0722*q[2]
 }
 function contrast(a,b){const x=luminance(a),y=luminance(b);return(Math.max(x,y)+.05)/(Math.min(x,y)+.05)}
 // JSON.parse discards duplicate keys. Reject them explicitly before validation
 // so native and browser validators never disagree about ambiguous documents.
 function rejectDuplicateKeys(source){
   let i=0;
   const white=()=>{while(/\s/.test(source[i]||'')&&i<source.length)i++};
   function quoted(){
     const start=i++;while(i<source.length){const c=source[i++];if(c==='\\'){i++;continue}if(c==='"')return JSON.parse(source.slice(start,i))}
     fail('$','无效的 JSON 字符串')
   }
   function val(depth){
     if(depth>MAX_DEPTH)fail('$','嵌套过深');
     white();const c=source[i];
     if(c==='"'){quoted();return}
     if(c==='{'){
       i++;white();const keys=new Set();if(source[i]==='}'){i++;return}
       for(;;){
         white();if(source[i]!=='"')fail('$','非法 JSON 键');
         const key=quoted();if(keys.has(key))fail('$','重复 JSON 键: '+key);keys.add(key);
         white();if(source[i++]!==':')fail('$','JSON 语法不合法');val(depth+1);white();
         const next=source[i++];if(next==='}')break;if(next!==',')fail('$','JSON 语法不合法')
       }return
     }
     if(c==='['){
       i++;white();if(source[i]===']'){i++;return}
       for(;;){val(depth+1);white();const next=source[i++];if(next===']')break;if(next!==',')fail('$','JSON 语法不合法')}return
     }
     const start=i;while(i<source.length&&!/[\s,\]}]/.test(source[i]))i++;
     if(start===i)fail('$','JSON 语法不合法')
   }
   val(0);white();if(i!==source.length)fail('$','JSON 语法不合法')
 }
 const NAV=['discover','favorites','library','creator','settings'];
 const SECTIONS=['intro','hero','toolbar','grid'];
 const SIDEBAR=['categories','sources','collection','status'];
 const ACTIONS=['preview','favorite','details','apply'];
 const COLOR_KEYS=['background','backgroundAlt','surface','surfaceAlt','text','muted','line','accent','accentText','success'];
 function validateTokens(t,p){
   exact(t,p,['colorScheme','colors','radius','surface','font']);
   choice(t.colorScheme,p+'.colorScheme',['light','dark']);
   exact(t.colors,p+'.colors',COLOR_KEYS);for(const k of COLOR_KEYS)hex(t.colors[k],p+'.colors.'+k);
   const c=t.colors;
   if(Math.min(contrast(c.text,c.surface),contrast(c.text,c.background))<4.5)fail(p+'.colors.text','正文与背景对比度至少 4.5:1');
   if(contrast(c.accentText,c.accent)<4.5)fail(p+'.colors.accentText','按钮文字对比度至少 4.5:1');
   if(contrast(c.muted,c.surface)<3.2)fail(p+'.colors.muted','辅助色对比度不足');
   exact(t.radius,p+'.radius',['panel','card','button']);
   number(t.radius.panel,p+'.radius.panel',0,32);number(t.radius.card,p+'.radius.card',0,28);number(t.radius.button,p+'.radius.button',0,99);
   exact(t.surface,p+'.surface',['opacity','blur','shadow']);
   number(t.surface.opacity,p+'.surface.opacity',75,100);number(t.surface.blur,p+'.surface.blur',0,20);
   choice(t.surface.shadow,p+'.surface.shadow',['none','soft','medium']);
   exact(t.font,p+'.font',['preset','scale']);choice(t.font.preset,p+'.font.preset',['system','editorial','mono-detail']);
   number(t.font.scale,p+'.font.scale',92,112);
 }
 const VIEWS=['discover','favorites','library','creator'];
 const DIALOGS=['settings','appearance','detail','sources','rules','playlist','diagnostics','topo','themeBuilder'];
 const DENSITY=['compact','comfortable','spacious'];
 function validateViewLayout(l,p,v2=false){
   exact(l,p,['shell','homepage','navigation','sidebar','carousel','search','cards','menu','breakpoints','profiles',...(v2?['density']:[])]);
   if(v2)choice(l.density,p+'.density',DENSITY);
   exact(l.shell,p+'.shell',['maxWidth','padding','gap']);
   number(l.shell.maxWidth,p+'.shell.maxWidth',960,1920);number(l.shell.padding,p+'.shell.padding',12,48);number(l.shell.gap,p+'.shell.gap',8,32);
   exact(l.homepage,p+'.homepage',['sections']);
   list(l.homepage.sections,p+'.homepage.sections',SECTIONS,2,4,['toolbar','grid']);
   if(l.homepage.sections.indexOf('toolbar')>l.homepage.sections.indexOf('grid'))fail(p+'.homepage.sections','筛选工具必须在网格之前');
   exact(l.navigation,p+'.navigation',['style','expandedWidth','railWidth','items']);
   choice(l.navigation.style,p+'.navigation.style',['pill','list','icons','tabs']);
   number(l.navigation.expandedWidth,p+'.navigation.expandedWidth',160,280);number(l.navigation.railWidth,p+'.navigation.railWidth',64,96);
   list(l.navigation.items,p+'.navigation.items',NAV,5,5,NAV);
   exact(l.sidebar,p+'.sidebar',['width','sections']);number(l.sidebar.width,p+'.sidebar.width',160,300);
   list(l.sidebar.sections,p+'.sidebar.sections',SIDEBAR,1,4);
   exact(l.carousel,p+'.carousel',['variant','controls','showDots']);
   choice(l.carousel.variant,p+'.carousel.variant',['panoramic','split','minimal']);
   choice(l.carousel.controls,p+'.carousel.controls',['edges','bottom']);bool(l.carousel.showDots,p+'.carousel.showDots');
   exact(l.search,p+'.search',['variant','width','placeholder']);
   choice(l.search.variant,p+'.search.variant',['pill','underline','box']);
   number(l.search.width,p+'.search.width',200,500);text(l.search.placeholder,p+'.search.placeholder',48);
   exact(l.cards,p+'.cards',['variant','ratio','gap','minWidth','showDetails','showBadges']);
   choice(l.cards.variant,p+'.cards.variant',['overlay','compact','editorial']);
   choice(l.cards.ratio,p+'.cards.ratio',['16:9','4:3','3:2']);number(l.cards.gap,p+'.cards.gap',8,30);
   number(l.cards.minWidth,p+'.cards.minWidth',144,360);bool(l.cards.showDetails,p+'.cards.showDetails');bool(l.cards.showBadges,p+'.cards.showBadges');
   exact(l.menu,p+'.menu',['mode','align','items']);
   choice(l.menu.mode,p+'.menu.mode',['popover','sheet','compact']);choice(l.menu.align,p+'.menu.align',['left','right']);
   list(l.menu.items,p+'.menu.items',ACTIONS,2,4,['preview','details']);
   exact(l.breakpoints,p+'.breakpoints',['compactMax','mediumMax']);
   number(l.breakpoints.compactMax,p+'.breakpoints.compactMax',600,920);
   number(l.breakpoints.mediumMax,p+'.breakpoints.mediumMax',l.breakpoints.compactMax+180,1600);
   exact(l.profiles,p+'.profiles',['wide','medium','compact']);
   for(const name of ['wide','medium','compact']){
     const q=l.profiles[name],path=p+'.profiles.'+name;
     exact(q,path,['nav','sidebar','search','columns','heroHeight','introAlign']);
     const narrow=name==='compact';
     choice(q.nav,path+'.nav',narrow?['top','bottom']:['top','left','rail']);
     choice(q.sidebar,path+'.sidebar',narrow?['none']:['none','left','right']);
     choice(q.search,path+'.search',['header','inline','sidebar']);
     if(q.sidebar==='none'&&q.search==='sidebar')fail(path+'.search','隐藏侧栏不能承载搜索');
     number(q.columns,path+'.columns',1,narrow?2:name==='medium'?4:6);
     number(q.heroHeight,path+'.heroHeight',narrow?160:180,narrow?300:name==='medium'?380:460);
     choice(q.introAlign,path+'.introAlign',['left','center']);
   }
 }
 function validateLayout(d){
   exact(d,'$',['schema','version','id','name','layout'],['description','tokens']);
   const v1=d.schema==='ccwall-layout/v1'&&d.version===1,v2=d.schema==='ccwall-layout/v2'&&d.version===2;
   if(!v1&&!v2)fail('$.schema','仅支持 ccwall-layout/v1(version=1) 或 ccwall-layout/v2(version=2)');
   if(typeof d.id!=='string'||!(/^[a-z0-9][a-z0-9-]{1,39}$/).test(d.id))fail('$.id','2–40 位小写字母、数字或连字符');
   text(d.name,'$.name',40);if(Object.hasOwn(d,'description'))text(d.description,'$.description',160,true);
   if(Object.hasOwn(d,'tokens')&&d.tokens!==null)validateTokens(d.tokens,'$.tokens');
   if(v1)validateViewLayout(d.layout,'$.layout');
   else{
     const l=d.layout,p='$.layout';
     exact(l,p,['views','creator','dialogs']);
     exact(l.views,p+'.views',VIEWS);
     for(const key of VIEWS)validateViewLayout(l.views[key],p+'.views.'+key,true);
     const c=l.creator,cp=p+'.creator';
     exact(c,cp,['preview','inspectorWidth','toolbar','density','libraryColumns','libraryCards','search']);
     choice(c.preview,cp+'.preview',['left','right','stacked']);
     number(c.inspectorWidth,cp+'.inspectorWidth',280,460);
     choice(c.toolbar,cp+'.toolbar',['top','bottom']);choice(c.density,cp+'.density',DENSITY);
     number(c.libraryColumns,cp+'.libraryColumns',2,5);
     choice(c.libraryCards,cp+'.libraryCards',['grid','list']);choice(c.search,cp+'.search',['header','inline']);
     exact(l.dialogs,p+'.dialogs',DIALOGS);
     for(const key of DIALOGS){
       const item=l.dialogs[key],dp=p+'.dialogs.'+key;
       exact(item,dp,['navigation','panel','width','density']);
       choice(item.navigation,dp+'.navigation',['left','right','top']);
       choice(item.panel,dp+'.panel',['stacked','split']);number(item.width,dp+'.width',480,1320);
       choice(item.density,dp+'.density',DENSITY);
     }
   }
   return deepFreeze(JSON.parse(JSON.stringify(d)));
 }
 function deepFreeze(x){if(x&&typeof x==='object'){for(const v of Object.values(x))deepFreeze(v);Object.freeze(x)}return x}
 function parseLayout(source){
   if(typeof source!=='string')fail('$','必须输入 JSON 文本');
   if(source.length>MAX_BYTES||new TextEncoder().encode(source).length>MAX_BYTES)fail('$','文件超过 64 KiB');
   // Optional UTF-8 BOM is accepted consistently by the offline renderer.
   source=source.replace(/^\uFEFF/,'');
   let parsed;try{parsed=JSON.parse(source)}catch(_){fail('$','JSON 语法无效')}
   rejectDuplicateKeys(source);
   if(!isObj(parsed))fail('$','必须为 JSON 对象');
   if(parsed.schema==='ccwall-theme/v1')return{kind:'legacy',value:null};
   return {kind:'layout',value:validateLayout(parsed)};
 }
 function restoreLayout(saved,defaultValue){
   const fallback=validateLayout(defaultValue);
   try{
     const d=parseLayout(saved);
     return d.kind==='legacy'?{kind:'legacy-default',value:fallback}:d
   }catch(err){return {kind:'safe-default',value:fallback,reason:String(err.message||err)}}
 }
 function viewLayout(doc,view='discover'){
   if(!doc)return null;
   if(doc.schema==='ccwall-layout/v2'&&doc.version===2)return VIEWS.includes(view)?doc.layout.views[view]:null;
   return doc.schema==='ccwall-layout/v1'&&doc.version===1&&view==='discover'?doc.layout:null;
 }
 function resolveProfile(doc,width,view='discover'){
   const l=viewLayout(doc,view);
   if(!l)return null;
   const n=typeof width==='number'&&Number.isFinite(width)?width:1024;
   const p=l.breakpoints,name=n<=p.compactMax?'compact':n<=p.mediumMax?'medium':'wide';
   return Object.assign({name},l.profiles[name]);
 }
 return Object.freeze({LayoutError,parseLayout,validateLayout,restoreLayout,resolveProfile,viewLayout,contrast,dlgIds:Object.freeze(DIALOGS.slice()),viewIds:Object.freeze(VIEWS.slice()),
   maxBytes:MAX_BYTES,navIds:Object.freeze(NAV.slice()),actions:Object.freeze(ACTIONS.slice())});
})();
export default CCLayout;
