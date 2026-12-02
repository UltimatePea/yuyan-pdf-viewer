#pragma once
#import <PDFKit/PDFKit.h>
#import "文本范围.h"

// 文言：较邻版之文，以词为度；页边行号、行末断词、越页之移，皆不为异。
// 汉语：相邻版本的词级差异。页边行号与页码（只含一个数的行，或行首行尾脱离正文的数）不参与比较；行尾连字符断开的词合并为一词，比较时忽略连字符；
// 在多页同一位置重复出现的页眉页脚不参与比较；仅因分页而换页的文字不算改动。只使用已验证的文本范围，从不读取 PDFSelection.string。
// 整段移动（越页，或位置未动而提取次序不同）与字符相同而分词不同的词，见 DiffMoveBlocks 与 DiffRejoin；完整的流程见 DiffAlign。
// 文言：词记其页、其位、其行之高下。汉语：每个词 24 字节：散列、页、字符范围，以及所在行的上缘（页坐标）和行高（八分之一点）。
// 行的上下位置用于概览条和逐处跳转，不必再向 PDFKit 询问每个范围的位置。
// 词表原样存入版本库：改动这个结构、散列或取词规则时，须将 原生桥.m 的 StoreFormat 加一，使旧的缓存作废重取。
typedef struct {uint64_t key;uint32_t loc;uint16_t page,len;float top;uint16_t tall,flags;} DiffToken;
// Ignored: a margin number. Joined: the rest of the word before it. Tail, Head: the last or first character sits beside a
// margin number that PDFKit glued to the word, and PDFKit reports that one character stretched across the line.
enum {DiffIgnored=1,DiffJoined=2,DiffTail=4,DiffHead=8,DiffSkipped=DiffIgnored|DiffJoined};
static const NSUInteger DiffCells=1<<22,DiffDepth=64,DiffMoveWindow=400,DiffSelectionLimit=20000,DiffBands=3,DiffRepeats=3,DiffAnchors=10,DiffAnchorReach=60,DiffShiftTries=4,DiffPlaceTries=48,DiffBoxBudget=5000;
static const CGFloat DiffPlaceSlack=1.5,DiffSetGap=30;
// Blocks: the least words of a run that moved to another page, how far a run may move, how many places are tried for one run,
// and the comparisons spent looking for runs. Rejoin: the most words of one hunk.
static const NSUInteger DiffBlockLeast=4,DiffBlockReach=4000,DiffBlockTries=8,DiffBlockBudget=4000000,DiffBlockRounds=3,DiffRejoinMost=64;

static BOOL DiffHyphen(unichar c) {return c=='-'||c==0x2010||c==0x2011||c==0x00AD;}
static BOOL DiffDigits(NSString *s) {
    for(NSUInteger i=0;i<s.length;i++){unichar c=[s characterAtIndex:i];if(c<'0'||c>'9')return NO;}
    return s.length>0;
}
static uint64_t DiffHash(NSString *s) {
    uint64_t h=1469598103934665603ULL;
    for(NSUInteger i=0;i<s.length;i++){h^=[s characterAtIndex:i];h*=1099511628211ULL;}
    return h;
}
// NFC, hyphens removed: "higher-order" and "higher-" + "order" compare equal.
static NSString *DiffWord(NSString *raw) {
    NSString *s=raw.precomposedStringWithCanonicalMapping;NSUInteger n=s.length,k=0;
    unichar *buffer=malloc((n+1)*sizeof(unichar));[s getCharacters:buffer range:NSMakeRange(0,n)];
    for(NSUInteger i=0;i<n;i++)if(!DiffHyphen(buffer[i]))buffer[k++]=buffer[i];
    NSString *out=k?[NSString stringWithCharacters:buffer length:k]:s;free(buffer);return out;
}

// 文言：罗马数字之值，非其式则零。汉语：小写或大写罗马数字的值（1 至 3999）；写法不规范的不算。
static NSUInteger DiffRoman(NSString *word) {
    static const NSUInteger values[]={1000,900,500,400,100,90,50,40,10,9,5,4,1};static NSString *const marks[]={@"m",@"cm",@"d",@"cd",@"c",@"xc",@"l",@"xl",@"x",@"ix",@"v",@"iv",@"i"};
    NSString *lower=word.lowercaseString;NSUInteger value=0,at=0;
    if(!lower.length||lower.length>15||(![lower isEqual:word]&&![word isEqual:word.uppercaseString]))return 0;
    for(NSUInteger k=0;k<13;k++)while([lower compare:marks[k] options:0 range:NSMakeRange(at,MIN(marks[k].length,lower.length-at))]==NSOrderedSame&&lower.length-at>=marks[k].length){
        value+=values[k];at+=marks[k].length;if(value>3999)return 0;
    }
    if(at!=lower.length)return 0;
    // Only the canonical spelling: writing the value back gives the same letters.
    NSMutableString *again=[NSMutableString new];NSUInteger rest=value;
    for(NSUInteger k=0;k<13;k++)while(rest>=values[k]){[again appendString:marks[k]];rest-=values[k];}
    return [again isEqual:lower]?value:0;
}
// 文言：逐行取词，记其页与位。汉语：在后台随文本行提取一并收集；每个 token 记录页、字符范围和归一化后的散列。
static NSUInteger DiffDigitRun(NSString *text,NSUInteger loc,NSUInteger len,BOOL trailing) {
    NSUInteger k=0;
    while(k<len){unichar c=[text characterAtIndex:trailing?loc+len-1-k:loc+k];if(c<'0'||c>'9')break;k++;}
    return k;
}
typedef struct {uint32_t first,lead,tail,page;float x,y;uint8_t hyphen,band;} DiffLine;
@interface DiffWords : NSObject
@property NSMutableData *tokens,*lines;
@property NSMutableArray<NSString *> *words;
@property NSMutableIndexSet *taken;
@property NSUInteger takenPage;
@property BOOL failed;
- (NSRect)boundsOf:(NSRange)range page:(PDFPage *)page;
- (void)addLine:(PDFSelection *)line page:(PDFPage *)page index:(NSUInteger)index text:(NSString *)text box:(NSRect)box;
- (NSData *)finish;
@end
@implementation DiffWords
- (instancetype)init {if((self=[super init])){_tokens=[NSMutableData new];_lines=[NSMutableData new];_words=[NSMutableArray new];}return self;}
- (NSRect)boundsOf:(NSRange)range page:(PDFPage *)page {return NSMaxRange(range)>page.numberOfCharacters?NSZeroRect:[[page selectionForRange:range] boundsForPage:page];}
// 文言：数离其邻，或横亘一行者，页边行号也。
// 汉语：PDFKit 把页边行号并入正文行时，这个数要么与相邻文字相距很远或左右颠倒，要么被拉伸成横跨整行的宽框（macOS 27 实测，
// 如“property100”中的 100 宽 377pt）。正文里的数字与相邻字符紧挨，不满足这些条件。
- (BOOL)marginNumber:(NSRange)number beside:(NSUInteger)neighbor after:(BOOL)after page:(PDFPage *)page {
    NSRect box=[self boundsOf:number page:page],other=[self boundsOf:NSMakeRange(neighbor,1) page:page];
    if(NSIsEmptyRect(box)||NSIsEmptyRect(other))return NO;
    CGFloat height=MAX(box.size.height,other.size.height),gap=after?NSMinX(box)-NSMaxX(other):NSMinX(other)-NSMaxX(box);
    BOOL reversed=after?NSMinX(box)+1<NSMinX(other):NSMinX(other)+1<NSMinX(box);
    return box.size.width>1.2*box.size.height*number.length||reversed||gap>.6*height;
}
- (void)addLine:(PDFSelection *)line page:(PDFPage *)page index:(NSUInteger)index text:(NSString *)text box:(NSRect)box {
    if(self.failed)return;
    NSUInteger first=self.tokens.length/sizeof(DiffToken),ranges=[line numberOfTextRangesOnPage:page];
    NSMutableArray<NSString *> *words=self.words;NSCharacterSet *space=NSCharacterSet.whitespaceAndNewlineCharacterSet;
    // 文言：一字不再取。汉语：PDFKit 报告的行可以互相重叠：以 ↦ 开头的公式行，其范围从上一行的最后一个字符起算（macOS 27 实测）。
    // 在页首，“上一行”是页边行号，于是行号的末位数字成了公式行的第一个词，行号一变就被标为改动。同一页上已被前面的行取过的字符不再取。
    if(!self.taken||self.takenPage!=index){self.taken=[NSMutableIndexSet new];self.takenPage=index;}
    NSMutableIndexSet *taken=self.taken;
    for(NSUInteger r=0;r<ranges;r++){
        NSRange range=[line rangeAtIndex:r onPage:page];
        if(range.location>text.length||range.length>text.length-range.location)continue;
        NSUInteger start=NSNotFound;
        for(NSUInteger c=range.location;c<=NSMaxRange(range);c++){
            BOOL gap=c==NSMaxRange(range)||[taken containsIndex:c]||[space characterIsMember:[text characterAtIndex:c]];
            if(!gap&&start==NSNotFound)start=c;
            if(!gap||start==NSNotFound)continue;
            NSString *word=DiffWord([text substringWithRange:NSMakeRange(start,c-start)]);
            DiffToken token={.key=DiffHash(word),.loc=(uint32_t)start,.page=(uint16_t)MIN(index,UINT16_MAX),.len=(uint16_t)MIN(c-start,UINT16_MAX),.top=(float)NSMaxY(box),.tall=(uint16_t)MAX(0,MIN(box.size.height*8,UINT16_MAX)),.flags=0};
            [self.tokens appendBytes:&token length:sizeof token];[words addObject:word];start=NSNotFound;
        }
        [taken addIndexesInRange:range];
    }
    NSUInteger count=words.count-first;if(!count)return;
    DiffToken *t=(DiffToken *)self.tokens.mutableBytes+first;
    // 文言：独行之数，行号或页码也。汉语：只含一个数的行是单独成行的行号或页码。
    if(count==1&&DiffDigits(words[first])){t[0].flags=DiffIgnored;return;}
    // The line's own margin number may end it, as a token ("… text 100") or glued to the last word ("property100").
    NSUInteger lead=0,tail=count-1,digits=DiffDigitRun(text,t[tail].loc,t[tail].len,YES);
    if(digits==t[tail].len){
        if([self marginNumber:NSMakeRange(t[tail].loc,digits) beside:t[tail-1].loc+t[tail-1].len-1 after:YES page:page]){t[tail].flags=DiffIgnored;tail--;}
    } else if(digits&&[self marginNumber:NSMakeRange(t[tail].loc+t[tail].len-digits,digits) beside:t[tail].loc+t[tail].len-digits-1 after:YES page:page]){
        t[tail].len-=digits;t[tail].flags|=DiffTail;words[first+tail]=DiffWord([text substringWithRange:NSMakeRange(t[tail].loc,t[tail].len)]);t[tail].key=DiffHash(words[first+tail]);
    }
    // Or it may open the line, as a token ("100 through …") or glued to the first word.
    digits=DiffDigitRun(text,t[0].loc,t[0].len,NO);
    if(digits==t[0].len){
        if(tail>0&&[self marginNumber:NSMakeRange(t[0].loc,digits) beside:t[1].loc after:NO page:page]){t[0].flags=DiffIgnored;lead=1;}
    } else if(digits&&[self marginNumber:NSMakeRange(t[0].loc,digits) beside:t[0].loc+digits after:NO page:page]){
        t[0].loc+=digits;t[0].len-=digits;t[0].flags|=DiffHead;words[first]=DiffWord([text substringWithRange:NSMakeRange(t[0].loc,t[0].len)]);t[0].key=DiffHash(words[first]);
    }
    BOOL hyphen=t[tail].len>1&&DiffHyphen([text characterAtIndex:t[tail].loc+t[tail].len-1]);
    DiffLine record={(uint32_t)first,(uint32_t)lead,(uint32_t)tail,(uint32_t)index,(float)NSMinX(box),(float)NSMinY(box),hyphen,0};
    [self.lines appendBytes:&record length:sizeof record];
}
// 文言：页首页末之文，屡见于诸页者，页眉页脚也，不较。行末断词，续于次行。
// 汉语：每页最上、最下各取至多三层文字（同一高度的行算一层）；同样的一层在至少三页的同一位置出现即为页眉页脚，不参与比较。
// 奇偶页交替的页眉在移动奇数页后会逐页不同，不这样处理就会在其后每一页被标为改动。
// “同一位置”指这一层的高度与左缘都相同（取整到点）。只看文字不看位置时，“≐” 上方那个被单独提取出来的点只要在三页上恰好成为页首或页末的一层，
// 就会被当作页眉而忽略；分页一变，换成另一处的点被忽略，原来的点就被标为改动。
// 随后合并断词：上一正文行以连字符结尾时，与下一正文行的第一个词合为一词；跨页时只有小写开头的片段才算续接。
- (NSData *)finish {
    if(self.failed)return [NSData data];
    DiffToken *t=self.tokens.mutableBytes;DiffLine *lines=self.lines.mutableBytes;NSUInteger count=self.lines.length/sizeof(DiffLine);
    NSCountedSet *seen=[NSCountedSet new];NSMutableDictionary<NSNumber *,NSString *> *bands=[NSMutableDictionary new];
    for(NSUInteger a=0,b;a<count;a=b){
        for(b=a;b<count&&lines[b].page==lines[a].page;)b++;
        // Top and bottom take turns, so a short page still has a bottom layer.
        for(uint8_t level=1;level<=DiffBands;level++)for(uint8_t side=0;side<2;side++){
            BOOL any=NO;float edge=0,left=FLT_MAX;uint8_t band=side*DiffBands+level;uint64_t key=1469598103934665603ULL;
            for(NSUInteger i=a;i<b;i++)if(!lines[i].band&&(!any||(side?lines[i].y<edge:lines[i].y>edge))){edge=lines[i].y;any=YES;}
            if(!any)break;
            for(NSUInteger i=a;i<b;i++){
                if(lines[i].band||fabsf(lines[i].y-edge)>3)continue;
                lines[i].band=band;left=MIN(left,lines[i].x);
                for(NSUInteger k=lines[i].first+lines[i].lead;k<=lines[i].first+lines[i].tail;k++){key^=t[k].key;key*=1099511628211ULL;}
            }
            NSString *name=[NSString stringWithFormat:@"%d:%llx:%ld:%ld",band,key,lroundf(edge),lroundf(left)];bands[@(a*8+band)]=name;[seen addObject:name];
        }
    }
    for(NSUInteger a=0,b;a<count;a=b){
        for(b=a;b<count&&lines[b].page==lines[a].page;)b++;
        for(uint8_t side=0;side<2;side++)for(uint8_t level=1;level<=DiffBands;level++){
            uint8_t band=side*DiffBands+level;NSString *name=bands[@(a*8+band)];
            if(!name||[seen countForObject:name]<DiffRepeats)break;
            for(NSUInteger i=a;i<b;i++)if(lines[i].band==band)for(NSUInteger k=lines[i].first+lines[i].lead;k<=lines[i].first+lines[i].tail;k++)t[k].flags=DiffIgnored;
        }
    }
    // 文言：页码以罗马数字者，邻页相续，亦不较。
    // 汉语：罗马数字页码。页首页末的层里只含一个罗马数字的行，若相邻页的同一高度有与它相差一的罗马数字，就是页码，不参与比较。
    // 它们在全文中各只出现一次，线性比较会拿来作锚点，把前言各页“钉”在一起：目录增加条目、其后的条目换页时，页内的文字就无法对齐。
    // 要求邻页相续，是为了不把恰好落在页末的单个变量（x、v、xi）当作页码。
    NSMutableArray<NSArray<NSNumber *> *> *numerals=[NSMutableArray new];
    for(NSUInteger i=0;i<count;i++){
        if(!lines[i].band||lines[i].lead!=lines[i].tail||(t[lines[i].first+lines[i].lead].flags&DiffIgnored))continue;
        NSUInteger value=DiffRoman(self.words[lines[i].first+lines[i].lead]);
        if(value)[numerals addObject:@[@(i),@(value)]];
    }
    for(NSUInteger x=0;x<numerals.count;x++)for(NSUInteger y=x+1;y<numerals.count;y++){
        NSUInteger i=numerals[x][0].unsignedIntegerValue,j=numerals[y][0].unsignedIntegerValue;
        if(lines[j].page>lines[i].page+1)break;
        if(lines[j].page!=lines[i].page+1||fabsf(lines[j].y-lines[i].y)>1.5f||numerals[y][1].unsignedIntegerValue!=numerals[x][1].unsignedIntegerValue+1)continue;
        t[lines[i].first+lines[i].lead].flags=DiffIgnored;t[lines[j].first+lines[j].lead].flags=DiffIgnored;
    }
    NSInteger head=-1;NSString *pending=nil;NSUInteger headPage=0;NSCharacterSet *lower=NSCharacterSet.lowercaseLetterCharacterSet;
    for(NSUInteger i=0;i<count;i++){
        NSUInteger lead=lines[i].first+lines[i].lead,tail=lines[i].first+lines[i].tail;BOOL joined=NO;
        if(t[lead].flags&DiffIgnored)continue;
        if(head>=0&&(headPage==lines[i].page||[lower characterIsMember:[self.words[lead] characterAtIndex:0]])){
            pending=[pending stringByAppendingString:self.words[lead]];t[head].key=DiffHash(pending);t[lead].flags|=DiffJoined;joined=YES;
        }
        if(!lines[i].hyphen)head=-1;
        else if(!(joined&&lead==tail)){head=tail;pending=self.words[tail];}
        headPage=lines[i].page;
    }
    return [self.tokens copy];
}
@end

// 文言：先去首尾之同，次以独见之词为锚，余以最长公共子列定之。
// 汉语：去除公共前后缀；大范围用两侧都只出现一次的词作锚点（耐心算法）分治；小范围用最长公共子序列。
static void DiffLCS(const uint64_t *a,NSUInteger a0,NSUInteger a1,const uint64_t *b,NSUInteger b0,NSUInteger b1,uint8_t *da,uint8_t *db) {
    NSUInteger n=a1-a0,m=b1-b0,w=m+1;uint16_t *t=calloc((n+1)*w,sizeof(uint16_t));
    for(NSUInteger i=n;i-->0;)for(NSUInteger j=m;j-->0;)
        t[i*w+j]=a[a0+i]==b[b0+j]?t[(i+1)*w+j+1]+1:MAX(t[(i+1)*w+j],t[i*w+j+1]);
    NSUInteger i=0,j=0;
    while(i<n&&j<m){
        if(a[a0+i]==b[b0+j]){i++;j++;}
        else if(t[(i+1)*w+j]>=t[i*w+j+1])da[a0+i++]=1;
        else db[b0+j++]=1;
    }
    while(i<n)da[a0+i++]=1;
    while(j<m)db[b0+j++]=1;
    free(t);
}
typedef struct {uint64_t key;uint32_t countA,countB,indexA,indexB;} DiffSlot;
static DiffSlot *DiffFind(DiffSlot *table,NSUInteger mask,uint64_t key) {
    NSUInteger i=(NSUInteger)(key*0x9E3779B97F4A7C15ULL>>20)&mask;
    while((table[i].countA||table[i].countB)&&table[i].key!=key)i=(i+1)&mask;
    table[i].key=key;return table+i;
}
static void DiffRange(const uint64_t *a,NSUInteger a0,NSUInteger a1,const uint64_t *b,NSUInteger b0,NSUInteger b1,uint8_t *da,uint8_t *db,NSUInteger depth) {
    while(a0<a1&&b0<b1&&a[a0]==b[b0]){a0++;b0++;}
    while(a0<a1&&b0<b1&&a[a1-1]==b[b1-1]){a1--;b1--;}
    NSUInteger n=a1-a0,m=b1-b0;
    if(!n||!m){memset(da+a0,1,n);memset(db+b0,1,m);return;}
    if(n*m<=DiffCells){DiffLCS(a,a0,a1,b,b0,b1,da,db);return;}
    NSUInteger found=0,*indexA=NULL,*indexB=NULL;
    if(depth<DiffDepth){
        NSUInteger capacity=16;while(capacity<2*(n+m))capacity<<=1;
        DiffSlot *table=calloc(capacity,sizeof(DiffSlot));
        for(NSUInteger i=a0;i<a1;i++){DiffSlot *slot=DiffFind(table,capacity-1,a[i]);slot->countA++;slot->indexA=(uint32_t)i;}
        for(NSUInteger j=b0;j<b1;j++){DiffSlot *slot=DiffFind(table,capacity-1,b[j]);slot->countB++;slot->indexB=(uint32_t)j;}
        indexA=malloc(n*sizeof(NSUInteger));indexB=malloc(n*sizeof(NSUInteger));
        for(NSUInteger i=a0;i<a1;i++){DiffSlot *slot=DiffFind(table,capacity-1,a[i]);if(slot->countA==1&&slot->countB==1){indexA[found]=i;indexB[found]=slot->indexB;found++;}}
        free(table);
    }
    if(!found){free(indexA);free(indexB);memset(da+a0,1,n);memset(db+b0,1,m);return;}
    // Longest increasing run of the anchors' positions in b.
    NSUInteger *tail=malloc(found*sizeof(NSUInteger)),*previous=malloc(found*sizeof(NSUInteger)),length=0;
    for(NSUInteger x=0;x<found;x++){
        NSUInteger low=0,high=length;
        while(low<high){NSUInteger middle=(low+high)/2;if(indexB[tail[middle]]<indexB[x])low=middle+1;else high=middle;}
        previous[x]=low?tail[low-1]:NSNotFound;tail[low]=x;if(low==length)length++;
    }
    NSUInteger *chain=malloc(length*sizeof(NSUInteger)),x=tail[length-1];
    for(NSUInteger l=length;l-->0;){chain[l]=x;x=previous[x];}
    NSUInteger atA=a0,atB=b0;
    for(NSUInteger l=0;l<length;l++){
        NSUInteger i=indexA[chain[l]],j=indexB[chain[l]];
        DiffRange(a,atA,i,b,atB,j,da,db,depth+1);atA=i+1;atB=j+1;
    }
    DiffRange(a,atA,a1,b,atB,b1,da,db,depth+1);
    free(indexA);free(indexB);free(tail);free(previous);free(chain);
}
static void DiffKeys(const uint64_t *a,NSUInteger n,const uint64_t *b,NSUInteger m,uint8_t *da,uint8_t *db) {
    memset(da,0,n);memset(db,0,m);DiffRange(a,0,n,b,0,m,da,db,0);
}
// 文言：文越页而移者，或位未易而序异者，删于彼而增于此，实未改也，故去其记。
// 汉语：分页变化会让文字越过页眉页脚，也会让 PDFKit 对表格、推理规则、证明步骤给出不同的提取次序（实测：只因页边行号变了，
// 同一页上位置完全没动的几组公式就换了先后）。线性比较于是在一处记删除、在另一处记新增。以下两条规则取消这类标记。
typedef NSRect (^DiffBox)(BOOL inNew,NSUInteger word);
typedef struct {const uint64_t *key;const uint32_t *page,*to;const uint8_t *was;NSUInteger count;} DiffSide;
// 文言：词在彼版之原位犹存者，非改也。
// 汉语：原位规则。一个被标记的词，若另一版本里同样的词仍在原位，就不是改动。“原位”相对它附近被比较算法配上对的词而言：
// 由近及远取这样的词，各得一个页和位移，逐个尝试（重复的词可能被交叉配对，给出错误的位移，所以不只取最近的一个）。
// 取消标记须同时满足三条：
// 一、附近被标记删去的该词与被标记新增的该词一样多。真正删去的词无此平衡；否则几行相同的文字删去一行后，下一行移入原位会被误认为没有改动。
// 二、按这个位移，该词在另一版本的那一页上原位仍在（不论它在那边是否被标记）。
// 三、它在本页阅读次序中的前一个词和后一个词也原位仍在。对齐的表格里删去一行、下一行上移时，“By”之类重复的词会落在同一位置，邻词则不会。
// 位置真正变了的同页换位仍算改动。返回另一版本中站在原位的那个词；它若也被标记，一并取消。
// The word of the other version that stands where `word` stood, moved by `shift`; candidates nearest to `hint` in reading order first.
static NSUInteger DiffFound(DiffBox box,BOOL inNew,const DiffSide *own,const DiffSide *other,NSUInteger word,NSUInteger from,NSUInteger to,NSPoint shift,NSUInteger hint) {
    NSRect was=box(inNew,word);if(NSIsEmptyRect(was))return NSNotFound;
    uint64_t key=own->key[word];NSUInteger near[DiffPlaceTries],found=0;
    for(NSUInteger k=from;k<to;k++){
        if(other->key[k]!=key)continue;
        NSUInteger distance=k>hint?k-hint:hint-k,at=found;
        while(at>0&&(near[at-1]>hint?near[at-1]-hint:hint-near[at-1])>distance)at--;
        if(at>=DiffPlaceTries)continue;
        for(NSUInteger slot=MIN(found,DiffPlaceTries-1);slot>at;slot--)near[slot]=near[slot-1];
        near[at]=k;if(found<DiffPlaceTries)found++;
    }
    for(NSUInteger x=0;x<found;x++){
        NSRect now=box(!inNew,near[x]);
        if(!NSIsEmptyRect(now)&&fabs(NSMinX(now)-NSMinX(was)-shift.x)<=DiffPlaceSlack&&fabs(NSMinY(now)-NSMinY(was)-shift.y)<=DiffPlaceSlack&&fabs(now.size.width-was.size.width)<=DiffPlaceSlack)return near[x];
    }
    return NSNotFound;
}
static NSUInteger DiffStands(DiffBox box,BOOL inNew,const DiffSide *own,const DiffSide *other,NSUInteger i) {
    uint64_t key=own->key[i];NSUInteger place=own->to[i],gone=0,come=0,lo=i,hi=i+1;
    for(NSUInteger k=i>DiffMoveWindow?i-DiffMoveWindow:0;k<MIN(own->count,i+DiffMoveWindow+1);k++)gone+=own->was[k]==1&&own->key[k]==key;
    for(NSUInteger k=place>DiffMoveWindow?place-DiffMoveWindow:0;k<MIN(other->count,place+DiffMoveWindow+1);k++)come+=other->was[k]==1&&other->key[k]==key;
    if(gone!=come)return NSNotFound;
    while(lo>0&&own->page[lo-1]==own->page[i])lo--;
    while(hi<own->count&&own->page[hi]==own->page[i])hi++;
    NSPoint tried[DiffShiftTries];uint32_t pages[DiffShiftTries];NSUInteger tries=0,seen=0;
    for(NSUInteger step=1;step<=DiffAnchorReach&&seen<DiffAnchors&&tries<DiffShiftTries;step++)for(int after=0;after<2&&tries<DiffShiftTries;after++){
        if(after?i+step>=hi:i<lo+step)continue;
        NSUInteger anchor=after?i+step:i-step;if(own->was[anchor])continue;
        seen++;
        NSUInteger match=own->to[anchor],from=match,to=match+1;uint32_t there=other->page[match];
        NSRect here=box(inNew,anchor),far=box(!inNew,match);if(NSIsEmptyRect(here)||NSIsEmptyRect(far))continue;
        NSPoint shift=NSMakePoint(NSMinX(far)-NSMinX(here),NSMinY(far)-NSMinY(here));BOOL repeated=NO;
        for(NSUInteger x=0;x<tries;x++)repeated|=pages[x]==there&&fabs(tried[x].x-shift.x)<=DiffPlaceSlack&&fabs(tried[x].y-shift.y)<=DiffPlaceSlack;
        if(repeated)continue;
        tried[tries]=shift;pages[tries++]=there;
        while(from>0&&other->page[from-1]==there)from--;
        while(to<other->count&&other->page[to]==there)to++;
        // Its neighbours in reading order most likely stand beside the word found.
        NSUInteger stands=DiffFound(box,inNew,own,other,i,from,to,shift,place);
        if(stands==NSNotFound)continue;
        if(i>lo&&DiffFound(box,inNew,own,other,i-1,from,to,shift,stands?stands-1:0)==NSNotFound)continue;
        if(i+1<hi&&DiffFound(box,inNew,own,other,i+1,from,to,shift,stands+1)==NSNotFound)continue;
        return stands;
    }
    return NSNotFound;
}
// 文言：删于此页而增于彼页者，易页也。
// 汉语：换页规则。一个被删的词若在新版 DiffMoveWindow 个词以内有相同的新增词，并且两者在旧版或新版中分处不同的页，取消这对标记。
// 随后对仍被标记的词逐一应用原位规则。box 为 nil 时只应用换页规则。
// Where each word falls in the other version under the linear comparison: the word matched with it, or the place of its hunk.
// The marks must come straight from that comparison, so that the unmarked words of both sides pair up in order.
static void DiffMap(NSUInteger n,NSUInteger m,const uint8_t *da,const uint8_t *db,uint32_t *toB,uint32_t *toA) {
    NSUInteger i=0,j=0;
    while(i<n||j<m){
        if(i<n&&j<m&&!da[i]&&!db[j]){toB[i]=(uint32_t)j;toA[j]=(uint32_t)i;i++;j++;}
        else if(i<n&&da[i]){toB[i]=(uint32_t)MIN(j,m-1);i++;}
        else if(j<m&&db[j]){toA[j]=(uint32_t)MIN(i,n-1);j++;}
        else break;
    }
}
// toB and toA come from DiffMap. joinedA and joinedB, which may be NULL, flag words that DiffRejoin unmarked after the map was made:
// they have no partner of their own, so they are neither counted as marked nor used to measure a shift.
static void DiffCancelMapped(const uint64_t *a,const uint32_t *pageA,NSUInteger n,const uint64_t *b,const uint32_t *pageB,NSUInteger m,uint8_t *da,uint8_t *db,DiffBox box,const uint32_t *toB,const uint32_t *toA,const uint8_t *joinedA,const uint8_t *joinedB) {
    NSUInteger i,j,added=0;
    for(j=0;j<m;j++)added+=db[j];
    // Added words by key, each key's words chained in order.
    NSUInteger capacity=16;while(capacity<2*added)capacity<<=1;
    DiffSlot *table=calloc(capacity,sizeof(DiffSlot));uint32_t *next=malloc(m*sizeof(uint32_t));
    uint8_t *wasDeleted=malloc(n),*wasAdded=malloc(m);
    for(i=0;i<n;i++)wasDeleted[i]=da[i]?1:joinedA&&joinedA[i]?2:0;
    for(j=0;j<m;j++)wasAdded[j]=db[j]?1:joinedB&&joinedB[j]?2:0;
    for(j=m;j-->0;){if(!db[j])continue;DiffSlot *slot=DiffFind(table,capacity-1,b[j]);next[j]=slot->countB?slot->indexB:UINT32_MAX;slot->indexB=(uint32_t)j;slot->countB=1;}
    for(i=0;i<n;i++){
        if(!da[i])continue;
        DiffSlot *slot=DiffFind(table,capacity-1,a[i]);if(!slot->countB)continue;
        NSUInteger at=toB[i],best=NSNotFound;
        // Words left far behind cannot match later deletions either.
        while(slot->indexB!=UINT32_MAX&&slot->indexB+DiffMoveWindow<at)slot->indexB=next[slot->indexB];
        for(uint32_t candidate=slot->indexB;candidate!=UINT32_MAX&&candidate<=at+DiffMoveWindow;candidate=next[candidate]){
            if(!db[candidate]||(pageB[at]==pageB[candidate]&&pageA[i]==pageA[toA[candidate]]))continue;
            if(best==NSNotFound||llabs((long long)candidate-(long long)at)<llabs((long long)best-(long long)at))best=candidate;
        }
        if(best!=NSNotFound){da[i]=0;db[best]=0;}
    }
    if(box){
        DiffSide old={a,pageA,toB,wasDeleted,n},new={b,pageB,toA,wasAdded,m};
        // The word found standing there is the same word: if it is marked too, its mark goes with this one.
        for(i=0;i<n;i++)if(da[i]){NSUInteger stands=DiffStands(box,NO,&old,&new,i);if(stands!=NSNotFound){da[i]=0;db[stands]=0;}}
        for(j=0;j<m;j++)if(db[j]){NSUInteger stands=DiffStands(box,YES,&new,&old,j);if(stands!=NSNotFound){db[j]=0;da[stands]=0;}}
    }
    free(table);free(next);free(wasDeleted);free(wasAdded);
}
// The two word-by-word rules alone, with their own map; the tests use this.
__unused static void DiffCancelMoves(const uint64_t *a,const uint32_t *pageA,NSUInteger n,const uint64_t *b,const uint32_t *pageB,NSUInteger m,uint8_t *da,uint8_t *db,DiffBox box) {
    if(!n||!m)return;
    uint32_t *toB=calloc(n,sizeof(uint32_t)),*toA=calloc(m,sizeof(uint32_t));
    DiffMap(n,m,da,db,toB,toA);DiffCancelMapped(a,pageA,n,b,pageB,m,da,db,box,toB,toA,NULL,NULL);
    free(toB);free(toA);
}

// 文言：成段而移者，或越页，或位未易而序异，皆非改也。
// 汉语：整段移动。前面两条规则逐词处理，各有限度：换页规则只看 DiffMoveWindow 个词以内，原位规则只从阅读次序中邻近的词取位移。
// 一段文字越过一整页的图（数百个词）移到后面的页，脚注随引用移到下一页，或者 PDFKit 把表格的一列从页首挪到页末读出，都超出这些限度。
// 这里先找出“段”：旧版某处与新版某处连续相同的一串词，相距不超过 DiffBlockReach 个词，线性比较没有把它们配上对
// （起点两边都被标记；串内每一对至少一边被标记，两端的词须两边都被标记，以免把碰巧相同的邻词卷入）。
// 两处不在同一页的，至少要 DiffBlockLeast 个词（更短的由换页规则在近处处理），并且这一段须在某个版本里位于一页之首或之末，或自身跨页：
// 分页造成的移动总是发生在页的边界上（页末的几行移到下页，脚注随引用换页，文字越过图表）。从一页中间挪到另一页中间的，是作者移动了文字，仍算改动。
// 同一页的不限长短，一个词也可以，但须每一行的位移都落在它上下最近的未改动文字的位移之间，并且横向位置未变，
// 才是 PDFKit 提取次序不同而位置未动（页面的纵向间距会伸缩，各处位移不尽相同，但自上而下单调变化）；位置真正变了的同页移动仍算改动。
// 不在页边界上的换页段也按这一条检验：整页内容顺移一页时，次序不同而位置未动的段仍不算改动。
// 一个起点可有多处同样的词可配，先试最长的，等长的先试近的，至多试 DiffBlockTries 处。
// 找到的段从两边的词序列中除去，再重新比较其余部分；段内的词不标记。
typedef NSString *(^DiffText)(BOOL inNew,NSUInteger word);
static BOOL DiffBlockStands(const uint32_t *pageA,const float *topA,NSUInteger n,const uint32_t *pageB,const float *topB,const uint8_t *da,const uint8_t *movedA,const uint8_t *movedB,const uint32_t *toB,NSUInteger i0,NSUInteger j0,NSUInteger length,NSUInteger seed,DiffBox box) {
    if(!box)return NO;
    uint32_t here=pageA[i0+seed],there=pageB[j0+seed];NSUInteger lo=i0+seed,hi=i0+seed+1,sample=NSNotFound,reference=NSNotFound;
    while(lo>0&&pageA[lo-1]==here)lo--;
    while(hi<n&&pageA[hi]==here)hi++;
    float lastOld=NAN,lastNew=NAN,nearest=FLT_MAX;
    for(NSUInteger k=0;k<length;k++){
        if(pageA[i0+k]!=here||pageB[j0+k]!=there)continue;
        float was=topA[i0+k],now=topB[j0+k];
        if(was==lastOld&&now==lastNew)continue;
        lastOld=was;lastNew=now;
        // The nearest unchanged lines above and below on this page; a line at the same height counts as both.
        BOOL above=NO,below=NO;float aboveGap=0,belowGap=0,aboveShift=0,belowShift=0;NSUInteger aboveWord=0,belowWord=0;
        for(NSUInteger w=lo;w<hi;w++){
            if(da[w]||movedA[w])continue;
            NSUInteger v=toB[w];if(pageB[v]!=there||movedB[v])continue;
            float gap=topA[w]-was,shift=topB[v]-topA[w];
            if(gap>=-.5f&&(!above||gap<aboveGap)){above=YES;aboveGap=gap;aboveShift=shift;aboveWord=w;}
            if(gap<=.5f&&(!below||-gap<belowGap)){below=YES;belowGap=-gap;belowShift=shift;belowWord=w;}
        }
        if(!above&&!below)return NO;
        float low=above&&below?MIN(aboveShift,belowShift):above?aboveShift:belowShift,high=above&&below?MAX(aboveShift,belowShift):low;
        if(now-was<low-DiffPlaceSlack||now-was>high+DiffPlaceSlack)return NO;
        BOOL upper=above&&(!below||aboveGap<=belowGap);float gap=upper?aboveGap:belowGap;
        if(gap<nearest){nearest=gap;reference=upper?aboveWord:belowWord;sample=k;}
    }
    if(sample==NSNotFound)return NO;
    NSRect was=box(NO,i0+sample),now=box(YES,j0+sample),before=box(NO,reference),after=box(YES,toB[reference]);
    if(NSIsEmptyRect(was)||NSIsEmptyRect(now)||NSIsEmptyRect(before)||NSIsEmptyRect(after))return NO;
    return fabs((NSMinX(now)-NSMinX(was))-(NSMinX(after)-NSMinX(before)))<=DiffPlaceSlack;
}
// Whether a run begins or ends its page or crosses a page break. Words of blocks already found do not count as text beside it.
static BOOL DiffBlockAtEdge(const uint32_t *page,const uint8_t *moved,NSUInteger count,NSUInteger start,NSUInteger length) {
    if(page[start]!=page[start+length-1])return YES;
    NSUInteger before=start,after=start+length;
    while(before>0&&moved[before-1])before--;
    while(after<count&&moved[after])after++;
    return !before||page[before-1]!=page[start]||after==count||page[after]!=page[start];
}
// Marks the words of the moved blocks in movedA and movedB; returns how many blocks it found.
static NSUInteger DiffMoveBlocks(const uint64_t *a,const uint32_t *pageA,const float *topA,NSUInteger n,const uint64_t *b,const uint32_t *pageB,const float *topB,NSUInteger m,const uint8_t *da,const uint8_t *db,uint8_t *movedA,uint8_t *movedB,DiffBox box) {
    if(!n||!m)return 0;
    uint32_t *toB=calloc(n,sizeof(uint32_t)),*toA=calloc(m,sizeof(uint32_t));NSUInteger i,j,added=0,found=0,budget=DiffBlockBudget;
    DiffMap(n,m,da,db,toB,toA);free(toA);
    for(j=0;j<m;j++)added+=db[j];
    if(!added){free(toB);return 0;}
    NSUInteger capacity=16;while(capacity<2*added)capacity<<=1;
    DiffSlot *table=calloc(capacity,sizeof(DiffSlot));uint32_t *next=malloc(m*sizeof(uint32_t));
    for(j=m;j-->0;){if(!db[j])continue;DiffSlot *slot=DiffFind(table,capacity-1,b[j]);next[j]=slot->countB?slot->indexB:UINT32_MAX;slot->indexB=(uint32_t)j;slot->countB=1;}
    for(i=0;i<n&&budget;i++){
        if(!da[i]||movedA[i])continue;
        DiffSlot *slot=DiffFind(table,capacity-1,a[i]);if(!slot->countB)continue;
        NSUInteger at=toB[i],kept=0;struct {NSUInteger place,left,length;} tries[DiffBlockTries];
        while(slot->indexB!=UINT32_MAX&&slot->indexB+DiffBlockReach<at)slot->indexB=next[slot->indexB];
        for(uint32_t candidate=slot->indexB;candidate!=UINT32_MAX&&candidate<=at+DiffBlockReach&&budget;candidate=next[candidate]){
            budget--;if(movedB[candidate])continue;
            NSUInteger left=0,right=0;
            while(left<i&&left<candidate&&budget&&a[i-left-1]==b[candidate-left-1]&&!movedA[i-left-1]&&!movedB[candidate-left-1]&&(da[i-left-1]||db[candidate-left-1])){left++;budget--;}
            while(i+right+1<n&&candidate+right+1<m&&budget&&a[i+right+1]==b[candidate+right+1]&&!movedA[i+right+1]&&!movedB[candidate+right+1]&&(da[i+right+1]||db[candidate+right+1])){right++;budget--;}
            while(left&&!(da[i-left]&&db[candidate-left]))left--;
            while(right&&!(da[i+right]&&db[candidate+right]))right--;
            NSUInteger length=left+1+right,slotAt=kept;long long far=llabs((long long)candidate-(long long)at);
            if(pageA[i]!=pageB[candidate]&&length<DiffBlockLeast)continue;
            while(slotAt>0&&(tries[slotAt-1].length<length||(tries[slotAt-1].length==length&&llabs((long long)tries[slotAt-1].place-(long long)at)>far)))slotAt--;
            if(slotAt>=DiffBlockTries)continue;
            for(NSUInteger x=MIN(kept,DiffBlockTries-1);x>slotAt;x--)tries[x]=tries[x-1];
            tries[slotAt].place=candidate;tries[slotAt].left=left;tries[slotAt].length=length;if(kept<DiffBlockTries)kept++;
        }
        for(NSUInteger x=0;x<kept;x++){
            NSUInteger i0=i-tries[x].left,j0=tries[x].place-tries[x].left,length=tries[x].length;
            BOOL paged=pageA[i]!=pageB[tries[x].place]&&(DiffBlockAtEdge(pageA,movedA,n,i0,length)||DiffBlockAtEdge(pageB,movedB,m,j0,length));
            if(!paged&&!DiffBlockStands(pageA,topA,n,pageB,topB,da,movedA,movedB,toB,i0,j0,length,tries[x].left,box))continue;
            memset(movedA+i0,1,length);memset(movedB+j0,1,length);found++;i=i0+length-1;break;
        }
    }
    free(toB);free(table);free(next);return found;
}
// 文言：字同而断异者，非改也。
// 汉语：字符相同而分词不同的不算改动。一个没有空格的长串在行末被拆成两段而没有连字符（“(IMIT” 与 “)(PROJ)”），或者 PDFKit 在两个版本里
// 对空格的判断不同，线性比较就在同一处一边记删除、一边记新增。逐处把两边的词连成字符串比较：自首尾两端，
// 凡字符相同、且两边都恰好在词的边界上结束的部分，取消标记。text 给出一个词归一化后的字符（含行末断词续接的部分）。
static void DiffRejoin(NSUInteger n,NSUInteger m,uint8_t *da,uint8_t *db,DiffText text) {
    NSUInteger i=0,j=0;
    while(i<n||j<m){
        if(i<n&&j<m&&!da[i]&&!db[j]){i++;j++;continue;}
        NSUInteger i0=i,j0=j;
        while(i<n&&da[i])i++;
        while(j<m&&db[j])j++;
        if(i==i0&&j==j0)break;
        NSUInteger gone=i-i0,come=j-j0;
        if(!gone||!come||gone+come>DiffRejoinMost)continue;
        NSMutableString *was=[NSMutableString new],*now=[NSMutableString new];NSUInteger endsA[DiffRejoinMost],endsB[DiffRejoinMost];BOOL known=YES;
        for(NSUInteger k=0;k<gone&&known;k++){NSString *word=text(NO,i0+k);if(!word.length)known=NO;else {[was appendString:word];endsA[k]=was.length;}}
        for(NSUInteger k=0;k<come&&known;k++){NSString *word=text(YES,j0+k);if(!word.length)known=NO;else {[now appendString:word];endsB[k]=now.length;}}
        if(!known)continue;
        NSUInteger least=MIN(was.length,now.length),head=0,x=0,y=0,headA=0,headB=0;
        while(head<least&&[was characterAtIndex:head]==[now characterAtIndex:head])head++;
        while(x<gone&&y<come&&MIN(endsA[x],endsB[y])<=head){
            if(endsA[x]==endsB[y]){x++;y++;headA=x;headB=y;}
            else if(endsA[x]<endsB[y])x++;
            else y++;
        }
        // From the end, among the words left.
        NSUInteger base=headA?endsA[headA-1]:0,tail=0,tailA=gone,tailB=come;least-=base;
        while(tail<least&&[was characterAtIndex:was.length-1-tail]==[now characterAtIndex:now.length-1-tail])tail++;
        for(NSInteger p=(NSInteger)gone-1,q=(NSInteger)come-1;p>=(NSInteger)headA&&q>=(NSInteger)headB;){
            NSUInteger fromA=was.length-(p?endsA[p-1]:0),fromB=now.length-(q?endsB[q-1]:0);
            if(MIN(fromA,fromB)>tail)break;
            if(fromA==fromB){tailA=p;tailB=q;p--;q--;}
            else if(fromA<fromB)p--;
            else q--;
        }
        for(NSUInteger k=0;k<gone;k++)if(k<headA||k>=tailA)da[i0+k]=0;
        for(NSUInteger k=0;k<come;k++)if(k<headB||k>=tailB)db[j0+k]=0;
    }
}
// 文言：改处可上下移者，使之始于行首。
// 汉语：一段删去或新增的词，若紧邻它的词与它首尾的词相同，这一段可以上下滑动而比较结果同样成立：相邻两行的后半相同、删去其中一行时，
// 去除公共后缀会把这一段滑成“上一行的后半加本行的开头”。只在能让这一段恰好由整行组成（始于行首、终于行末）时才滑动，取滑得最少的位置。
// 不为别的理由滑动：同一行上两个相同的记号（并排两列各自的右括号）之间滑动没有益处，还会让其中一个与位置不同的那个配对。
static void DiffSlide(const uint64_t *keys,const uint32_t *pages,const float *tops,NSUInteger n,uint8_t *marks) {
    for(NSUInteger start=0;start<n;){
        if(!marks[start]){start++;continue;}
        NSUInteger end=start,up=0,down=0;
        while(end<n&&marks[end])end++;
        while(start>up&&!marks[start-up-1]&&keys[start-up-1]==keys[end-up-1])up++;
        while(end+down<n&&!marks[end+down]&&keys[start+down]==keys[end+down])down++;
        NSInteger best=0;BOOL whole=NO;
        for(NSInteger shift=-(NSInteger)up;shift<=(NSInteger)down;shift++){
            NSUInteger from=start+shift,to=end+shift;
            BOOL opens=!from||pages[from-1]!=pages[from]||tops[from-1]!=tops[from],closes=to==n||pages[to-1]!=pages[to]||tops[to-1]!=tops[to];
            if(opens&&closes&&(!whole||llabs(shift)<llabs(best))){whole=YES;best=shift;}
        }
        if(whole&&best){memset(marks+start,0,end-start);memset(marks+start+best,1,end-start);}else best=0;
        start=MAX(end,end+best);
    }
}
// 文言：先较其序，次去成段之移，次合断异之词，终察零散之移。
// 汉语：完整的比较：线性比较，并把可滑动的改动滑到行的边界上；找出整段移动并除去，重新比较其余部分（至多 DiffBlockRounds 轮）；合并分词不同的词；最后逐词应用换页与原位规则。
// da、db 给出每个词最终是否标记。box、text 以完整序列中的词序号取位置与字符，可为 nil。
// partner 可为 NULL；否则给出新版每个词在旧版中的对应词（除去整段移动之后由线性比较配上对的），没有则为 UINT32_MAX。
static void DiffAlign(const uint64_t *a,const uint32_t *pageA,const float *topA,NSUInteger n,const uint64_t *b,const uint32_t *pageB,const float *topB,NSUInteger m,uint8_t *da,uint8_t *db,DiffBox box,DiffText text,uint32_t *partner) {
    DiffKeys(a,n,b,m,da,db);DiffSlide(a,pageA,topA,n,da);DiffSlide(b,pageB,topB,m,db);
    if(partner)for(NSUInteger k=0;k<m;k++)partner[k]=UINT32_MAX;
    if(!n||!m)return;
    // The working copy leaves out the blocks found so far; fromA and fromB give each of its words' place in the full sequences.
    uint64_t *ka=malloc(n*sizeof(uint64_t)),*kb=malloc(m*sizeof(uint64_t));uint32_t *pa=malloc(n*sizeof(uint32_t)),*pb=malloc(m*sizeof(uint32_t)),*fromA=malloc(n*sizeof(uint32_t)),*fromB=malloc(m*sizeof(uint32_t));
    float *ta=malloc(n*sizeof(float)),*tb=malloc(m*sizeof(float));uint8_t *xa=malloc(n),*xb=malloc(m),*movedA=malloc(n),*movedB=malloc(m);NSUInteger na=n,nb=m;
    memcpy(ka,a,n*sizeof(uint64_t));memcpy(kb,b,m*sizeof(uint64_t));memcpy(pa,pageA,n*sizeof(uint32_t));memcpy(pb,pageB,m*sizeof(uint32_t));
    memcpy(ta,topA,n*sizeof(float));memcpy(tb,topB,m*sizeof(float));memcpy(xa,da,n);memcpy(xb,db,m);
    for(NSUInteger k=0;k<n;k++)fromA[k]=(uint32_t)k;
    for(NSUInteger k=0;k<m;k++)fromB[k]=(uint32_t)k;
    DiffBox placed=box?^NSRect(BOOL inNew,NSUInteger word){return box(inNew,(inNew?fromB:fromA)[word]);}:nil;
    DiffText worded=text?^NSString *(BOOL inNew,NSUInteger word){return text(inNew,(inNew?fromB:fromA)[word]);}:nil;
    for(NSUInteger round=0;round<DiffBlockRounds&&na&&nb;round++){
        memset(movedA,0,na);memset(movedB,0,nb);
        if(!DiffMoveBlocks(ka,pa,ta,na,kb,pb,tb,nb,xa,xb,movedA,movedB,placed))break;
        NSUInteger kept=0;
        for(NSUInteger k=0;k<na;k++)if(!movedA[k]){ka[kept]=ka[k];pa[kept]=pa[k];ta[kept]=ta[k];fromA[kept]=fromA[k];kept++;}
        na=kept;kept=0;
        for(NSUInteger k=0;k<nb;k++)if(!movedB[k]){kb[kept]=kb[k];pb[kept]=pb[k];tb[kept]=tb[k];fromB[kept]=fromB[k];kept++;}
        nb=kept;
        DiffKeys(ka,na,kb,nb,xa,xb);DiffSlide(ka,pa,ta,na,xa);DiffSlide(kb,pb,tb,nb,xb);
    }
    if(na&&nb){
        // The pairing is fixed before words are rejoined: a word split in two on one side would shift every pair after it.
        uint32_t *toB=calloc(na,sizeof(uint32_t)),*toA=calloc(nb,sizeof(uint32_t));
        DiffMap(na,nb,xa,xb,toB,toA);memset(movedA,0,na);memset(movedB,0,nb);
        if(partner)for(NSUInteger k=0;k<nb;k++)if(!xb[k])partner[fromB[k]]=fromA[toA[k]];
        if(worded){
            memcpy(movedA,xa,na);memcpy(movedB,xb,nb);DiffRejoin(na,nb,xa,xb,worded);
            for(NSUInteger k=0;k<na;k++)movedA[k]=movedA[k]&&!xa[k];
            for(NSUInteger k=0;k<nb;k++)movedB[k]=movedB[k]&&!xb[k];
        }
        DiffCancelMapped(ka,pa,na,kb,pb,nb,xa,xb,placed,toB,toA,movedA,movedB);
        free(toB);free(toA);
    }
    memset(da,0,n);memset(db,0,m);
    for(NSUInteger k=0;k<na;k++)da[fromA[k]]=xa[k];
    for(NSUInteger k=0;k<nb;k++)db[fromB[k]]=xb[k];
    free(ka);free(kb);free(pa);free(pb);free(fromA);free(fromB);free(ta);free(tb);free(xa);free(xb);free(movedA);free(movedB);
}

// 文言：两版相应之行，以齐其滚。汉语：两个版本相应的行，供并排对照时对齐滚动：新版某页某行（以行的上缘记）对应旧版某页某行。
// newTall、oldTall 是这一行在两个版本中的高度。
// 取自线性比较配上对的词，每个新行取其第一个配对的词；按新版中的位置排列后，只留下在旧版中也不回头的最长一串，
// 这样从新版位置到旧版位置的映射是单调的，滚动不会来回跳。换了提取次序而位置未动的行自然留在串里，真正移走的行被略去。
typedef struct {uint32_t newPage,oldPage;float newTop,oldTop,newTall,oldTall;} DiffPair;
static NSData *DiffChain(NSData *found) {
    NSUInteger count=found.length/sizeof(DiffPair);if(!count)return [NSData data];
    DiffPair *pairs=malloc(found.length);memcpy(pairs,found.bytes,found.length);
    mergesort_b(pairs,count,sizeof(DiffPair),^int(const void *x,const void *y){
        const DiffPair *one=x,*two=y;
        if(one->newPage!=two->newPage)return one->newPage<two->newPage?-1:1;
        return one->newTop>two->newTop?-1:one->newTop<two->newTop?1:0;
    });
    NSUInteger kept=0;
    for(NSUInteger i=0;i<count;i++)if(!kept||pairs[i].newPage!=pairs[kept-1].newPage||pairs[i].newTop!=pairs[kept-1].newTop)pairs[kept++]=pairs[i];
    // Depth in the old version: pages in order, and within a page from the top down.
    double *deep=malloc(kept*sizeof(double));NSUInteger *tail=malloc(kept*sizeof(NSUInteger)),*previous=malloc(kept*sizeof(NSUInteger)),length=0;
    for(NSUInteger x=0;x<kept;x++){
        deep[x]=pairs[x].oldPage*1e6+(1e5-pairs[x].oldTop);
        NSUInteger low=0,high=length;
        while(low<high){NSUInteger middle=(low+high)/2;if(deep[tail[middle]]<=deep[x])low=middle+1;else high=middle;}
        previous[x]=low?tail[low-1]:NSNotFound;tail[low]=x;if(low==length)length++;
    }
    NSMutableData *out=[NSMutableData dataWithLength:length*sizeof(DiffPair)];DiffPair *chain=out.mutableBytes;NSUInteger x=length?tail[length-1]:NSNotFound;
    for(NSUInteger l=length;l-->0;){chain[l]=pairs[x];x=previous[x];}
    free(pairs);free(deep);free(tail);free(previous);return out;
}

// 文言：相应之行为锚；二版间距不同，则于其空处追之。
// 汉语：把相应的行换算成对齐滚动的锚点，锚点之间按比例换算。depths 每对两个数：该行上缘在新版、旧版中的深度（各页首尾相接、自文首起算的点数）；
// tall 是行高（可为 NULL）。输出每个锚点两个数，在两个版本中都递增。相邻两对之间，两个版本的间距若不同（其间一版多出文字或空白，
// 或只有一版在此换页），两版共有的那段间距按 1:1 走：行本身跟着这一行，行后共有的空白前一半跟着上一行、后一半跟着下一行；
// 中间留 hold 点，多出内容的一版在这几点里独自走完多出的部分。于是改动前后的行在两栏中等高，滚过新增的一段时另一栏停在它插入的地方；
// 留出的几点使换算在边界处不因取整而跳变。
static NSData *DiffScrollAnchors(const double *depths,const float *tall,NSUInteger count,double hold) {
    NSMutableData *out=[NSMutableData dataWithCapacity:6*count*sizeof(double)];
    for(NSUInteger k=0;k<count;k++){
        [out appendBytes:depths+2*k length:2*sizeof(double)];if(k+1==count)break;
        double fresh=depths[2*k+2]-depths[2*k],old=depths[2*k+3]-depths[2*k+1],common=MIN(fresh,old);
        if(fabs(fresh-old)<=.5||common<=hold)continue;
        double line=MIN(tall?MAX(0,tall[k]):0,common),before=MIN((common+line)/2-hold/2,common-hold),after=before+hold;
        double held[2]={depths[2*k]+before,depths[2*k+1]+before};[out appendBytes:held length:sizeof held];
        if(after<common){double next[2]={depths[2*k+2]-(common-after),depths[2*k+3]-(common-after)};[out appendBytes:next length:sizeof next];}
    }
    return out;
}

// 文言：合两版之词，定其增删。汉语：返回两个版本各自按 token 标记的改动，以及改动的词数。
static NSData *DiffFlags(NSData *tokens,const uint32_t *token,NSUInteger count,const uint8_t *changed,NSUInteger *total) {
    const DiffToken *t=tokens.bytes;NSUInteger n=tokens.length/sizeof(DiffToken);
    NSMutableData *out=[NSMutableData dataWithLength:n];uint8_t *flags=out.mutableBytes;*total=0;
    for(NSUInteger k=0;k<count;k++){
        if(!changed[k])continue;
        NSUInteger i=token[k];flags[i]=1;(*total)++;
        for(NSUInteger next=i+1;next<n&&(t[next].flags&DiffSkipped);next++)if(t[next].flags&DiffJoined)flags[next]=1;
    }
    return out;
}
static NSDictionary *DiffCompute(NSData *oldTokens,NSData *newTokens,PDFDocument *oldDocument,PDFDocument *newDocument) {
    NSData *sides[2]={oldTokens,newTokens};uint64_t *keys[2];uint32_t *token[2],*page[2];float *top[2];NSUInteger count[2]={0,0};uint8_t *changed[2];
    for(int s=0;s<2;s++){
        const DiffToken *t=sides[s].bytes;NSUInteger n=sides[s].length/sizeof(DiffToken);
        keys[s]=malloc((n+1)*sizeof(uint64_t));token[s]=malloc((n+1)*sizeof(uint32_t));page[s]=malloc((n+1)*sizeof(uint32_t));top[s]=malloc((n+1)*sizeof(float));changed[s]=calloc(n+1,1);
        for(NSUInteger i=0;i<n;i++)if(!(t[i].flags&DiffSkipped)){keys[s][count[s]]=t[i].key;token[s][count[s]]=(uint32_t)i;page[s][count[s]]=t[i].page;top[s][count[s]]=t[i].top;count[s]++;}
    }
    const uint32_t *oldToken=token[0],*newToken=token[1];
    // 文言：取词之位，限其次数。汉语：词的位置取自 PDFKit，每次比较至多取 DiffBoxBudget 个，用尽后其余的词保持标记。
    // 与粘连行号相邻的那个字符位置不可靠，不计入。
    NSMutableDictionary<NSNumber *,NSValue *> *boxes=[NSMutableDictionary new];__block NSUInteger budget=DiffBoxBudget;
    DiffBox box=oldDocument&&newDocument?^NSRect(BOOL inNew,NSUInteger word){
        NSNumber *name=@(2*word+(inNew?1:0));NSValue *known=boxes[name];if(known)return known.rectValue;
        if(!budget)return NSZeroRect;
        budget--;
        const DiffToken *t=(const DiffToken *)(inNew?newTokens:oldTokens).bytes+(inNew?newToken:oldToken)[word];PDFDocument *document=inNew?newDocument:oldDocument;
        NSUInteger start=t->loc+(t->flags&DiffHead?1:0),end=t->loc+t->len-(t->flags&DiffTail?1:0);NSRect rect=NSZeroRect;
        if(end>start&&t->page<document.pageCount){
            PDFPage *target=[document pageAtIndex:t->page];
            if(end<=target.numberOfCharacters)rect=[[target selectionForRange:NSMakeRange(start,end-start)] boundsForPage:target];
        }
        boxes[name]=[NSValue valueWithRect:rect];return rect;
    }:nil;
    // 文言：取词之字。汉语：一个词归一化后的字符，连同行末断词续接到它的各段；每页的文本只取一次。
    NSMutableDictionary<NSNumber *,NSString *> *texts=[NSMutableDictionary new];
    DiffText text=oldDocument&&newDocument?^NSString *(BOOL inNew,NSUInteger word){
        NSData *tokens=inNew?newTokens:oldTokens;const DiffToken *t=tokens.bytes;NSUInteger total=tokens.length/sizeof(DiffToken);PDFDocument *document=inNew?newDocument:oldDocument;
        NSMutableString *out=[NSMutableString new];
        for(NSUInteger k=(inNew?newToken:oldToken)[word],first=k;k<total;k++){
            if(k>first&&!(t[k].flags&DiffSkipped))break;
            if(k>first&&!(t[k].flags&DiffJoined))continue;
            if(t[k].page>=document.pageCount)return nil;
            NSNumber *name=@(2*(NSUInteger)t[k].page+(inNew?1:0));NSString *all=texts[name];
            if(!all){all=[document pageAtIndex:t[k].page].string?:@"";texts[name]=all;}
            if(t[k].loc>all.length||t[k].len>all.length-t[k].loc)return nil;
            [out appendString:DiffWord([all substringWithRange:NSMakeRange(t[k].loc,t[k].len)])];
        }
        return out;
    }:nil;
    uint32_t *partner=malloc((count[1]+1)*sizeof(uint32_t));
    DiffAlign(keys[0],page[0],top[0],count[0],keys[1],page[1],top[1],count[1],changed[0],changed[1],box,text,partner);
    NSUInteger deleted=0,added=0;
    NSData *oldFlags=DiffFlags(oldTokens,token[0],count[0],changed[0],&deleted),*newFlags=DiffFlags(newTokens,token[1],count[1],changed[1],&added);
    // One pair for each line of the new version that has a matched word.
    NSMutableData *lines=[NSMutableData new];const DiffToken *oldWords=oldTokens.bytes,*newWords=newTokens.bytes;uint32_t lastPage=UINT32_MAX;float lastTop=0;
    for(NSUInteger k=0;k<count[1];k++){
        if(partner[k]==UINT32_MAX)continue;
        const DiffToken *now=newWords+token[1][k],*was=oldWords+token[0][partner[k]];
        if(now->page==lastPage&&now->top==lastTop)continue;
        lastPage=now->page;lastTop=now->top;
        DiffPair pair={now->page,was->page,now->top,was->top,now->tall/8.f,was->tall/8.f};[lines appendBytes:&pair length:sizeof pair];
    }
    NSData *pairs=DiffChain(lines);
    for(int s=0;s<2;s++){free(keys[s]);free(token[s]);free(page[s]);free(top[s]);free(changed[s]);}
    free(partner);
    return @{@"old":oldFlags,@"new":newFlags,@"deleted":@(deleted),@"added":@(added),@"pairs":pairs};
}
// 文言：相连之词合为一段而染之。汉语：同页且相邻的改动词合并为一个范围；被忽略的行号会断开范围，不被染色。
// 与粘连行号相邻的那个字符位置不可靠，不纳入范围，并在此处断开。返回 [页, 起点, 长度, 上缘, 下缘]，上下缘取自各词所在的行。
static NSArray<NSArray<NSNumber *> *> *DiffRuns(NSData *tokens,NSData *flags) {
    const DiffToken *t=tokens.bytes;const uint8_t *f=flags.bytes;NSUInteger n=MIN(tokens.length/sizeof(DiffToken),flags.length);
    NSMutableArray *out=[NSMutableArray new];
    for(NSUInteger i=0;i<n;){
        if(!f[i]){i++;continue;}
        NSUInteger page=t[i].page,start=t[i].loc+(t[i].flags&DiffHead?1:0),end=t[i].loc+t[i].len-(t[i].flags&DiffTail?1:0);BOOL closed=(t[i].flags&DiffTail)!=0;
        float top=t[i].top,bottom=t[i].top-t[i].tall/8.f;i++;
        while(!closed&&i<n&&f[i]&&t[i].page==page&&!(t[i].flags&DiffHead)&&t[i].loc>=end&&t[i].loc-end<=2){
            end=t[i].loc+t[i].len-(t[i].flags&DiffTail?1:0);closed=(t[i].flags&DiffTail)!=0;
            top=MAX(top,t[i].top);bottom=MIN(bottom,t[i].top-t[i].tall/8.f);i++;
        }
        if(end>start)[out addObject:@[@(page),@(start),@(end-start),@(top),@(bottom)]];
    }
    return out;
}
// 文言：近者合为一处，以便逐处览之。
// 汉语：把改动范围合成“处”，供“上一处/下一处”逐处跳转：同页且上下相距不超过 DiffSetGap 点的范围合为一处，按页、自上而下排列。
// 输入每项为 [页, 上缘, 下缘, 是否为删除]，输出每项记页、上下缘和其中新增、删除范围的个数。
// 并排对照时，删除的范围换算到新版中的位置之后，还带着它在旧版中的页与上缘（第五、六项）；一处若以这样的范围开头，otherPage、otherTop 记下它。
static NSArray<NSDictionary *> *DiffSets(NSArray<NSArray<NSNumber *> *> *marks) {
    NSArray<NSArray<NSNumber *> *> *sorted=[marks sortedArrayUsingComparator:^NSComparisonResult(NSArray<NSNumber *> *x,NSArray<NSNumber *> *y){
        NSComparisonResult page=[x[0] compare:y[0]];return page!=NSOrderedSame?page:[y[1] compare:x[1]];
    }];
    NSMutableArray *sets=[NSMutableArray new];__block NSNumber *page=nil;__block double top=0,bottom=0;__block NSUInteger added=0,deleted=0;__block NSArray<NSNumber *> *first=nil;
    void (^close)(void)=^{
        NSMutableDictionary *set=[@{@"page":page,@"top":@(top),@"bottom":@(bottom),@"added":@(added),@"deleted":@(deleted)} mutableCopy];
        if(first.count>5){set[@"otherPage"]=first[4];set[@"otherTop"]=first[5];}
        [sets addObject:set];
    };
    for(NSArray<NSNumber *> *mark in sorted){
        if(page&&(![page isEqual:mark[0]]||bottom-mark[1].doubleValue>DiffSetGap)){close();page=nil;}
        // 排序之后每处的第一项上缘最高；同样高的几项里，带旧版位置的优先。
        if(!page){page=mark[0];top=mark[1].doubleValue;bottom=mark[2].doubleValue;added=deleted=0;first=mark;}
        else {if(mark[1].doubleValue>=top&&mark.count>5&&first.count<=5)first=mark;top=MAX(top,mark[1].doubleValue);bottom=MIN(bottom,mark[2].doubleValue);}
        if(mark[3].boolValue)deleted++;else added++;
    }
    if(page)close();
    return sets;
}
static NSArray<PDFSelection *> *DiffSelections(PDFDocument *document,NSData *tokens,NSData *flags,NSColor *color) {
    NSMutableArray *out=[NSMutableArray new];
    for(NSArray<NSNumber *> *run in DiffRuns(tokens,flags)){
        NSUInteger page=run[0].unsignedIntegerValue;NSRange range=NSMakeRange(run[1].unsignedIntegerValue,run[2].unsignedIntegerValue);
        if(out.count>=DiffSelectionLimit)break;
        if(page>=document.pageCount)continue;
        PDFPage *target=[document pageAtIndex:page];if(NSMaxRange(range)>target.numberOfCharacters)continue;
        PDFSelection *selection=[target selectionForRange:range];
        if(selection&&ValidSelection(selection)){selection.color=color;[out addObject:selection];}
    }
    return out;
}
