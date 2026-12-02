// 文言：二版并列，左旧右新，其滚相齐。汉语：并排对照视图回归。真实 Wasm-GC/PDFKit，后台运行不抢焦点。
'use strict';
process.env.YY_VIEWER_BACKGROUND='1';
const fs=require('node:fs'),os=require('node:os'),path=require('node:path'),assert=require('node:assert/strict');
const {layout}=require('./夹具.cjs');const root=fs.mkdtempSync(path.join(os.tmpdir(),'阅卷 对照 '));
process.env.YY_JUMP_POINTS_DIRECTORY=path.join(root,'points');const file=path.join(root,'paper.pdf');
// 文言：百八十行，页三十行。次版于第三十五行后增三行，删第一百行；三版又易一词。
// 汉语：180 个逻辑行，每页 30 行。第二版在 row35 之后插入三行、删去 row100，其后的行因此逐页挪动；第三版再改 row170 的一个词。
const row=i=>`row${i} keeps its steady words in place`,fresh=['fresh first inserted line','fresh second inserted line','fresh third inserted line'];
const paged=rows=>{const pages=[];for(let p=0;p*30<rows.length;p++)pages.push(rows.slice(p*30,p*30+30).map((text,k)=>[72,730-k*18,12,text]));return layout(pages);};
const base=Array.from({length:180},(_,i)=>row(i)),edited=[...base.slice(0,36),...fresh,...base.slice(36,100),...base.slice(101)];
const one=paged(base),two=paged(edited),three=paged(edited.map(text=>text.startsWith('row170 ')?text.replace('steady','altered'):text));
// 一行在某版本中的页与高度：行的上缘比基线高约 9 点，取基线上 6 点处，离这一行最近。
const where=(rows,text)=>{const i=rows.indexOf(text);return [Math.floor(i/30),730-(i%30)*18+6];},squeezed=text=>text.replace(/\s+/g,'');
// 一处高亮可以跨几行；按行拆开。
const texts=list=>list.flatMap(item=>item.text.split('\n')).map(text=>text.trim()).filter(Boolean);
let api,checks=0;const json=JSON.stringify,state=()=>api('inspect'),compare=()=>api('inspectCompare'),diff=()=>api('inspectDiff'),rect=s=>(s.match(/-?[\d.]+/g)||[]).map(Number);
function check(value,message){const c=compare();assert.ok(value,message+' '+json({on:c.on,other:c.other,own:c.own,leader:c.leader,ownLine:c.ownLine,otherLine:c.otherLine,ownPlace:c.ownPlace,otherPlace:c.otherPlace,zoom:c.zoom,frames:[c.otherFrame,c.ownFrame],status:state().status}));checks++;console.log('PASS '+message);}
function same(actual,expected,message){assert.deepEqual(actual,expected,message);checks++;console.log('PASS '+message);}
function* wait(f,label,timeout=10000){const start=Date.now();while(!f()){if(Date.now()-start>timeout)throw Error('Timeout '+label+' '+json(state()));yield;}}
function* write(data){const count=api('inspectVersions').length;fs.writeFileSync(file,data);yield* wait(()=>api('inspectVersions').length===count+1&&state().versionIndex===count,'new version');}
// 把右栏（或左栏）的某一行放到基准线上，返回两栏基准线处的行。
const show=(pane,rows,text)=>{api('testCompareSpot',[pane,...where(rows,text)]);const c=compare();return [c.ownLine,c.otherLine];};
function* scenario(){
 yield* wait(()=>state().pages===6,'open');let c=compare();
 check(!c.on&&!c.menuOn&&!c.menuEnabled&&c.key==='c'&&c.hidden.every(Boolean)&&api('testCompareMenu')===0&&!compare().on,'with a single version there is nothing to compare and the menu item is disabled');
 yield* write(two);const single=state().zoom;
 check(compare().menuEnabled&&api('testCompareMenu')===1,'View → Compare Side by Side is available once there are two versions');c=compare();
 check(c.on&&c.menuOn&&c.other===0&&c.own===1&&c.otherPages===6&&state().pages===7&&c.hidden.every(hidden=>!hidden),'it shows the earlier version on the left and the version being read on the right');
 same([rect(c.otherFrame),rect(c.line),rect(c.ownFrame)],[[14,30,482,720],[496,30,1,738],[497,30,483,720]],'the two panes share the page area equally, with a line between them');
 check(c.otherLabel.startsWith('Version 1 · ')&&c.ownLabel.startsWith('Version 2 · ')&&rect(c.otherLabelFrame)[1]>=750&&rect(c.ownLabelFrame)[0]>497,'a label above each pane names its version');
 const half=single*(483-28)/(966-28);
 check(Math.abs(c.zoom[0]-half)<.002&&Math.abs(c.zoom[1]-c.zoom[0])<1e-6&&c.fit,'fit-to-width fits one pane, and both panes have the same zoom');
 same([texts(diff().added),texts(c.deleted)],[fresh,[row(100)]],'added words are green on the right; words the newer version deleted are red on the left');
 check(c.deletedShown===1&&diff().deleted.length===0&&state().status.includes(' · +12 −7 ·')&&c.pairs>170,'the status counts both, and the right pane shows no deletions of its own');
 same(show('own',edited,row(20)),[squeezed(row(20)),squeezed(row(20))],'before the first change both panes show the same line at the same height');
 c=compare();check(c.ownPlace[0]===0&&c.otherPlace[0]===0&&Math.abs(c.ownPlace[1]-c.otherPlace[1])<1.5,'and at the same place of the page');
 same(show('own',edited,row(50)),[squeezed(row(50)),squeezed(row(50))],'after three inserted lines the left pane still shows the line the right pane shows');
 c=compare();check(c.ownPlace[0]===1&&c.otherPlace[0]===1&&Math.abs(c.otherPlace[1]-c.ownPlace[1]-54)<1.5,'although that line sits three lines lower in the newer version');
 same(show('own',edited,row(62)),[squeezed(row(62)),squeezed(row(62))],'a line pushed onto the next page is aligned with its place on the earlier page');
 c=compare();check(c.ownPlace[0]===2&&c.otherPlace[0]===2,'here both are on the third page');
 same(show('own',edited,row(57)),[squeezed(row(57)),squeezed(row(57))],'so is a line that moved across the page break');
 c=compare();check(c.ownPlace[0]===2&&c.otherPlace[0]===1,'the panes then show different pages');
 const turned=compare().otherPageChanges;
 same(show('own',edited,row(150)),[squeezed(row(150)),squeezed(row(150))],'after the deleted line the panes are still aligned');
 // 跟随的一栏由程序滚动。程序滚动不带“实时滚动”通知，PDFKit 便不更新这一栏的当前页；补发之后，它在下一轮事件循环更新，与用户滚动时相同。
 yield* wait(()=>compare().otherPageChanges>turned,'page of the following pane');c=compare();
 check(c.pages[0]===5&&[c.otherPlace[0],c.otherPlace[0]+1].includes(c.pages[1]),'PDFKit learns the current page of the pane that follows, as when the reader scrolls it');
 const inside=show('own',edited,fresh[1]);
 check(inside[0]===squeezed(fresh[1])&&[squeezed(row(35)),squeezed(row(36))].includes(inside[1])&&compare().leader==='own','inside the inserted lines the left pane waits between the two lines around them');
 same(show('other',base,row(120)),[squeezed(row(120)),squeezed(row(120))],'scrolling the left pane makes the right pane follow');
 check(compare().leader==='other','the left pane then leads');
 // 右栏跟随时，它的当前页与工具栏的页码也要更新：页码取自 PDFKit 的当前页。
 yield* wait(()=>{const d=compare();return [d.ownPlace[0],d.ownPlace[0]+1].includes(d.pages[0]);},'page of the right pane');c=compare();
 check(c.ownPlace[0]===4&&c.pageField===String(c.pages[0]+1)&&c.leader==='other','when the right pane follows, the page field shows the page it has reached');
 const held=show('other',base,row(100));
 check(held[1]===squeezed(row(100))&&[squeezed(row(99)),squeezed(row(101))].includes(held[0]),'at the deleted line the right pane waits beside it');
 same(show('own',edited,row(40)),[squeezed(row(40)),squeezed(row(40))],'navigating in the right pane makes it lead again');
 check(compare().leader==='own','the right pane leads after it is moved');
 const zoom=state().zoom;api('testPosition',[2,zoom*1.5,400]);c=compare();
 check(Math.abs(c.zoom[0]-zoom*1.5)<1e-6&&Math.abs(c.zoom[1]-c.zoom[0])<1e-6&&c.ownLine===c.otherLine&&c.ownLine.length>10,'zooming the right pane zooms the left pane and keeps them aligned');
 api('testOtherZoom',[zoom]);c=compare();
 check(Math.abs(c.zoom[0]-zoom)<1e-6&&Math.abs(c.zoom[1]-zoom)<1e-6&&!c.fit&&c.leader==='other','zooming the left pane zooms the right pane');
 api('testFit');check(compare().fit&&compare().leader==='own'&&Math.abs(compare().zoom[1]-half)<.002,'Fit to Width applies to both panes');
 let sets=api('inspectChanges').sets;
 same(sets.map(set=>[set.page,set.added,set.deleted]),[[1,1,0],[3,0,1]],'the changes to step through are the insertion and the deletion, each at its place in the newer version');
 // 某一行在两栏中各比基准线高出多少点；两数相等，这一行在两栏中就等高。
 const above=(d,r)=>[where(edited,row(r))[1]-d.ownPlace[1],where(base,row(r))[1]-d.otherPlace[1]];
 show('own',edited,row(20));api('testChangeStep',[1]);c=compare();
 check(api('inspectChanges').index===0&&state().status.includes(' · Change 1/2 ·')&&c.ownLine===squeezed(fresh[0])&&[squeezed(row(35)),squeezed(row(36))].includes(c.otherLine),'Next Change puts the insertion on the reference line of the right pane, with its surroundings on the left');
 // 新增的一段开始之处：它前面的那一行在两栏中等高，不被拉长到整段新增文字。相差不超过行间空白的一半加两点（这里行距 18 点）。
 let gap=above(c,35);check(c.ownPlace[0]===1&&c.otherPlace[0]===1&&gap[0]-gap[1]>=-.5&&gap[0]-gap[1]<=6&&c.leader==='own','where the inserted lines begin, the line before them is at the same height in both panes');
 api('testChangeStep',[1]);c=compare();
 check(api('inspectChanges').index===1&&state().status.includes(' · Change 2/2 ·')&&c.otherLine===squeezed(row(100))&&[squeezed(row(99)),squeezed(row(101))].includes(c.ownLine),'Next Change then goes to where the deleted line was, and the left pane shows it');
 // 以删除开头的一处：被删文字的上缘正在左栏的基准线上，左栏带头；它前面的那一行在两栏中仍然等高。
 gap=above(c,99);check(sets[1].otherPage===3&&c.otherPlace[0]===3&&Math.abs(c.otherPlace[1]-sets[1].otherTop)<.75&&c.leader==='other'&&Math.abs(gap[0]-gap[1])<=6,'the deleted line starts on the reference line of the left pane, which leads; the line before it is at the same height in both panes');
 api('testMode',[0]);c=compare();check(c.mode[0]===0&&c.mode[1]===0,'single-page display applies to both panes');
 api('testCompareSpot',['own',...where(edited,row(57))]);c=compare();const pageOf=(rows,text)=>Math.floor(rows.findIndex(line=>squeezed(line)===text)/30);
 check(c.ownPlace[0]===2&&c.ownLine.startsWith('row')&&c.otherPlace[0]===pageOf(base,c.ownLine),'in single-page display, where a whole page is in view, the left pane shows the page that holds the line on the reference line of the right pane');
 api('testCompareSpot',['own',...where(edited,row(130))]);c=compare();
 check(c.ownPlace[0]===4&&c.otherPlace[0]===pageOf(base,c.ownLine),'and follows when the right pane turns to another page');
 api('testMode',[1]);check(compare().mode.join()==='1,1','continuous display returns in both panes');
 api('historyStep',[-1]);yield* wait(()=>state().versionIndex===0,'first version');c=compare();
 check(c.on&&c.own===0&&c.other===-1&&c.otherPages===0&&c.otherLabel==='No earlier version with different words'&&c.ownLabel.startsWith('Version 1 · ')&&!c.deleted.length&&!diff().added.length,'the first version has nothing to its left');
 api('historyStep',[1]);yield* wait(()=>state().versionIndex===1,'second version');c=compare();
 check(c.other===0&&c.otherPages===6&&texts(c.deleted).length===1&&texts(diff().added).length===3,'stepping forward brings the comparison back');
 show('own',edited,row(140));yield* write(three);c=compare();
 check(c.own===2&&c.other===1&&c.otherLabel.startsWith('Version 2 · ')&&c.ownLabel.startsWith('Version 3 · ')&&c.otherPages===7,'a new build moves on: the previous build is now on the left');
 same([texts(diff().added),texts(c.deleted)],[['altered'],['steady']],'and the panes show what that build changed');
 check(c.ownLine===c.otherLine&&c.ownLine.length>10&&state().page===c.otherPlace[0],'the reading place is kept and the panes stay aligned');
 api('removeVersion',[1]);c=compare();
 check(c.own===1&&c.other===0&&c.otherPages===6&&texts(diff().added).length===4&&texts(c.deleted).sort().join('|')===[row(100),'steady'].sort().join('|'),'removing the middle version compares the newest version with the first');
 api('testDiff',[0]);c=compare();
 check(c.on&&!c.deleted.length&&!diff().added.length&&rect(c.otherFrame)[0]===0&&rect(c.otherFrame)[2]===489&&rect(c.ownFrame)[0]===490&&c.ownLine===c.otherLine,'with highlights turned off the two panes remain, aligned and unmarked');
 api('testDiff',[1]);check(texts(compare().deleted).length===2&&rect(compare().otherFrame)[0]===14,'turning highlights on marks both panes again');
 show('own',edited,row(90));const before=state().anchor.text;
 check(api('testCompareShortcut')===true,'the menu bar handles ⌃⌘C');c=compare();
 check(!c.on&&!c.menuOn&&c.hidden.every(Boolean)&&json(rect(c.ownFrame))===json([14,30,966,738])&&Math.abs(state().zoom-single)<.002,'it closes the left pane and gives the page area back');
 check(state().anchor.text===before&&before.startsWith('row9'),'the reading passage is kept when the comparison closes');
 api('testCompare',[1]);c=compare();
 check(c.on&&state().anchor.text===before&&c.ownLine===c.otherLine&&c.ownLine.startsWith('row')&&Math.abs(state().zoom-half)<.002,'and when it opens again, with both panes aligned');
 api('testCompare',[0]);
 api('historyStep',[-1]);yield* wait(()=>state().versionIndex===0,'older');
 check(texts(diff().deleted).length===2&&!compare().deleted.length,'without the comparison an older version again shows what the next version deletes');
 api('testCompare',[1]);api('close');c=compare();check(c.on&&c.otherPages===0&&c.other===-1&&c.otherLabel===''&&c.ownLabel==='','closing the document empties both panes');
 const ui=api('inspectUI');check(!ui.active&&!ui.visible&&!ui.canBecomeKey&&!ui.canBecomeMain,'compare view tests remain hidden and cannot take focus');
 api('quit');console.log(json({passed:checks,directory:root}));
}
fs.writeFileSync(file,one);
let last=0,flow=scenario();try{require('../源码/宿主.cjs').run({pdf:file,hook:a=>{api=a;if(Date.now()-last<15)return;last=Date.now();flow.next();}});}catch(error){console.error(error);process.exitCode=1;if(api)api('quit');}
