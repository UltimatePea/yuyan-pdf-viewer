// 文言：停其版而不去之，较文则越之；复启则如故，重启犹记。汉语：停用版本回归。真实 Wasm-GC/PDFKit，分两个进程验证重启前后的状态，后台运行不抢焦点。
// 一：停用、重新启用、与并排对照和删除的配合；二：重启后停用的选择仍在。
'use strict';
process.env.YY_VIEWER_BACKGROUND='1';
const fs=require('node:fs'),os=require('node:os'),path=require('node:path'),assert=require('node:assert/strict'),cp=require('node:child_process');
const {layout}=require('./夹具.cjs');
const phase=Number(process.env.YY_DISABLE_PHASE||1),root=phase>1?process.env.YY_DISABLE_ROOT:fs.mkdtempSync(path.join(os.tmpdir(),'阅卷 停用 '));
const file=path.join(root,'paper.pdf'),notes=path.join(root,'notes.json'),base=path.join(root,'versions');
process.env.YY_JUMP_POINTS_DIRECTORY=path.join(root,'points');process.env.YY_VERSIONS_DIRECTORY=base;
// 文言：四页，页三十行。乙为误改，丙复其旧而别有所改，丁又改一处，戊复改他处。
// 汉语：B 在 A 上做了一处不想要的改动；C 把它改回去，并在同一页另做一处真正的改动；D 在 C 上再改一处；E 在 D 上又改一处。
const sheet=(p,changed={})=>Array.from({length:30},(_,i)=>[72,730-i*18,12,`Page ${p} line ${i} ${changed[i]||'steady'} words here`]);
const make=changes=>layout([0,1,2,3].map(p=>sheet(p,changes[p])));
const A=make({}),B=make({1:{5:'unwanted'}}),C=make({1:{20:'wanted'}}),D=make({1:{20:'wanted'},3:{9:'fourth'}}),E=make({0:{2:'extra'},1:{20:'wanted'},3:{9:'fourth'}});
const json=JSON.stringify;let api,checks=0;
const state=()=>api('inspect'),versions=()=>api('inspectVersions'),diff=()=>api('inspectDiff'),menu=()=>api('inspectVersionMenu'),entry=title=>menu().find(i=>i.title===title);
const stored=()=>api('inspectStore').files,off=()=>versions().map(v=>v.disabled?1:0).join(''),marks=()=>stored().filter(n=>n.endsWith('.disabled')),words=list=>list.map(w=>w.text).sort().join(' ');
// “版本”菜单里某个版本的那一行，以及 Disable Version 子菜单里它的那一项。
const listed=n=>menu().find(i=>i.title.startsWith(`Version ${n} — `)),choice=n=>entry('Disable Version').items.find(i=>i.title.startsWith(`Version ${n} — `));
const toggle=n=>api('testVersionMenu',['Disable Version',choice(n).title]),stem=n=>String(Math.round(versions()[n-1].time)).padStart(14,'0')+'-'+versions()[n-1].digest;
function check(value,message){assert.ok(value,message+' '+json({versions:versions().length,index:state().versionIndex,off:off(),added:words(diff().added),deleted:words(diff().deleted),status:state().status,marks:marks().length}));checks++;console.log('PASS '+message);}
function* wait(f,label,timeout=10000){const start=Date.now();while(!f()){if(Date.now()-start>timeout)throw Error('Timeout '+label+' '+json(state()));yield;}}
function* delay(ms){const t=Date.now();while(Date.now()-t<ms)yield;}
function* write(data){const count=versions().length;fs.writeFileSync(file,data);yield* wait(()=>versions().length===count+1&&state().versionIndex===count,'new version');}
function* select(index){api('history',[index]);yield* wait(()=>state().versionIndex===index,'select '+index);}
function* first(){
 yield* wait(()=>state().pages===4,'open');yield* write(B);yield* write(C);yield* write(D);
 let m=menu();
 check(json(m.slice(3,8).map(i=>i.title))===json(['-','Disable This Version','Disable Version','-','Remove This Version'])&&m[4].enabled&&!m[4].on&&m[4].key===''&&m[5].enabled&&m[5].key==='','the Versions menu offers Disable This Version and Disable Version, without shortcuts');
 check(m[5].items.length===4&&m[5].items.every(i=>i.enabled&&!i.on)&&m[5].items[0].title.endsWith('(Latest)')&&off()==='0000','the submenu lists every version, and none is disabled at first');
 yield* select(2);
 check(words(diff().added)==='steady wanted'&&state().status.includes(' +2'),'the third version is compared with the unwanted edit before it');
 // 停用第二版：第三版改与第一版相比较，只剩真正的改动。什么也没有删除。
 const commits=state().commits,anchor=state().anchor.text;
 check(toggle(2)===1&&off()==='0100'&&versions().length===4,'Disable Version disables the chosen version and removes nothing');
 check(words(diff().added)==='wanted'&&state().status.includes(' +1')&&!state().status.includes(' +2'),'the version after it is now compared with the version before it: only the real change is marked');
 check(state().versionIndex===2&&state().commits===commits&&state().anchor.text===anchor&&!state().status.includes('disabled'),'the version on screen and the reading place stay as they were');
 check(json(marks())===json([stem(2)+'.disabled'])&&fs.statSync(path.join(api('inspectStore').folder,marks()[0])).size===0&&stored().includes(stem(2)+'.pdf'),'the choice is stored beside the version as an empty file; the stored PDF stays');
 check(listed(2).title.endsWith('(Disabled)')&&choice(2).on&&!choice(3).on&&!entry('Disable This Version').on&&!listed(3).title.includes('Disabled'),'the menu marks the disabled version, and ticks it in the submenu');
 // 第一版“下一版将删去”的词：停用前是第二版改掉的第 5 行，停用后是第三版改掉的第 20 行。
 yield* select(0);
 let sets=api('inspectChanges').sets;
 check(words(diff().deleted)==='steady'&&sets.length===1&&sets[0].page===1&&sets[0].top<500,'an earlier version shows what the next enabled version deletes');
 // 停用的版本自己仍可查看，并与前后启用的版本相比较。
 yield* select(1);
 check(state().status.includes('Viewing version 2/4 (disabled)')&&words(diff().added)==='unwanted'&&words(diff().deleted)==='steady unwanted','a disabled version can still be viewed; the status says so, and it is compared with its enabled neighbours');
 check(entry('Disable This Version').on&&listed(2).on,'Disable This Version is ticked while a disabled version is on screen');
 check(api('testVersionMenu',['Disable This Version'])===1&&off()==='0000'&&!marks().length&&!state().status.includes('disabled')&&!entry('Disable This Version').on,'choosing it again enables the version and removes the stored choice');
 yield* select(0);sets=api('inspectChanges').sets;
 check(sets.length===1&&sets[0].top>500,'the first version is again compared with the second');
 // 停用多个版本：最新版与更早的版本相比较。
 yield* select(3);toggle(2);
 check(words(diff().added)==='fourth'&&off()==='0100','the latest version is compared with the version before it, which is enabled');
 toggle(3);
 check(off()==='0110'&&words(diff().added)==='fourth wanted'&&state().status.includes(' +2')&&marks().length===2,'with two versions disabled the latest is compared with the first: both real changes are marked');
 // 并排对照：左栏是此前最近的启用的版本。
 api('testCompare',[1]);let c=api('inspectCompare');
 check(c.on&&c.other===0&&c.own===3&&c.otherLabel.startsWith('Version 1 · '),'side by side, the left pane shows the nearest earlier version that is enabled');
 toggle(3);c=api('inspectCompare');
 check(off()==='0100'&&c.other===2&&c.otherLabel.startsWith('Version 3 · ')&&words(diff().added)==='fourth','enabling a version brings it back as the one compared with, in both panes');
 api('testCompare',[0]);
 // 停用正在显示的最新版：它仍在屏幕上；此后新的构建越过它相比较。
 check(api('testVersionMenu',['Disable This Version'])===1&&off()==='0101'&&state().versionIndex===3&&state().status.includes(' · Version 4/4 (disabled)')&&words(diff().added)==='fourth','the latest version can be disabled while it is on screen, and stays there');
 yield* write(E);
 check(state().versionIndex===4&&versions().length===5&&off()==='01010'&&words(diff().added)==='extra fourth'&&!state().status.includes('disabled'),'a new build is compared with the nearest enabled version, not with the disabled one before it');
 // 删除一个停用的版本，它的标记文件一并删除。
 const gone=stem(2)+'.disabled',kept=stem(4)+'.disabled';
 api('removeVersion',[1]);
 check(versions().length===4&&off()==='0010'&&json(marks())===json([kept])&&!stored().includes(gone),'removing a disabled version removes its stored choice too');
 fs.writeFileSync(notes,json({off:off(),marks:marks()}));api('close');
 const child=cp.spawnSync(process.env.YY_TEST_NODE||'node',[__filename],{env:{...process.env,YY_DISABLE_PHASE:'2',YY_DISABLE_ROOT:root},encoding:'utf8',timeout:60000});
 process.stdout.write(child.stdout);if(child.status!==0)console.error(child.stderr);
 check(child.status===0,'part 2 passes in a new process');checks+=(child.stdout.match(/^PASS /mg)||[]).length;
 const ui=api('inspectUI');check(!ui.active&&!ui.visible&&!ui.canBecomeKey&&!ui.canBecomeMain,'disable-version tests remain hidden and cannot take focus');
 api('quit');console.log(json({passed:checks,directory:root}));
}
function* second(){
 const saved=JSON.parse(fs.readFileSync(notes,'utf8'));
 check(state().versionCount===4&&state().versionIndex===3&&off()===saved.off&&json(marks())===json(saved.marks),'after a restart the disabled version is still disabled');
 check(words(diff().added)==='extra fourth'&&listed(3).title.endsWith('(Disabled)')&&choice(3).on,'the latest version is compared past it, and the menu marks it');
 check(!versions()[2].document&&versions()[1].words,'the disabled version is not read from disk for the comparison');
 yield* wait(()=>state().loads>=1,'live read');yield* delay(300);
 check(versions().length===4&&off()===saved.off,'reading the unchanged file changes nothing');
 check(toggle(3)===1&&off()==='0000'&&!marks().length&&words(diff().added)==='extra','enabling it after the restart compares the latest version with it again');
 api('quit');
}
let flow=phase===2?second():first();
if(phase===1)fs.writeFileSync(file,A);
let last=0;try{require('../源码/宿主.cjs').run({pdf:file,hook:a=>{api=a;if(Date.now()-last<15)return;last=Date.now();flow.next();}});}catch(error){console.error(error);process.exitCode=1;if(api)api('quit');}
