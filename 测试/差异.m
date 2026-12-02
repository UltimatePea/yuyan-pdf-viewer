// 文言：验较文之术：同者不记，增删必记，行号、断词、越页之移不为异。汉语：不依赖窗口的差异算法与取词测试。
#import <Cocoa/Cocoa.h>
#import "../源码/差异.h"
@interface TestLine : PDFSelection
@property NSRange range;
@end
@implementation TestLine
- (NSUInteger)numberOfTextRangesOnPage:(PDFPage *)page {return 1;}
- (NSRange)rangeAtIndex:(NSUInteger)index onPage:(PDFPage *)page {return self.range;}
@end
// 文言：拟页边之数，或置左缘，或横亘一行。汉语：模拟 PDFKit 报告的位置。margin 中的字符是页边行号：
// 整段都在页边时位于左缘小框内；stretched 或只部分属于页边时是横跨整行的宽框（macOS 27 对并入行尾的行号如此报告）。其余字符每列 6pt。
@interface TestWords : DiffWords
@property NSString *text;
@property NSIndexSet *margin,*merged;
@property BOOL stretched;
@end
@implementation TestWords
- (NSRect)boundsOf:(NSRange)range page:(PDFPage *)page {
    // 文言：跨行相并之字，其框既宽且高。汉语：merged 中的字符被 PDFKit 跨行并在一起，报告为一个又宽又高的框（实测 75×108pt）。
    if([self.merged intersectsIndexesInRange:range])return NSMakeRect(48,0,75,108);
    if([self.margin intersectsIndexesInRange:range])return self.stretched||![self.margin containsIndexesInRange:range]?NSMakeRect(-80,0,377,13.8):NSMakeRect(40,0,3.3*range.length,12);
    NSUInteger start=[self.text rangeOfString:@"\n" options:NSBackwardsSearch range:NSMakeRange(0,range.location)].location,column=0;
    for(NSUInteger i=start==NSNotFound?0:start+1;i<range.location;i++)if(![self.margin containsIndex:i])column++;
    return NSMakeRect(72+6*column,0,6*range.length,12);
}
@end
static int Passed;
static void Check(BOOL condition,NSString *label){if(!condition){fprintf(stderr,"FAIL %s\n",label.UTF8String);exit(1);}Passed++;printf("PASS %s\n",label.UTF8String);}
static NSUInteger Count(const uint8_t *d,NSUInteger n){NSUInteger c=0;for(NSUInteger i=0;i<n;i++)c+=d[i];return c;}
// The words left unmarked on both sides must be the same sequence.
static BOOL Consistent(const uint64_t *a,NSUInteger n,const uint64_t *b,NSUInteger m,const uint8_t *da,const uint8_t *db){
    NSUInteger i=0,j=0;
    for(;;){while(i<n&&da[i])i++;while(j<m&&db[j])j++;if(i==n||j==m)return i==n&&j==m;if(a[i++]!=b[j++])return NO;}
}
static NSUInteger Common(const uint64_t *a,NSUInteger n,const uint64_t *b,NSUInteger m){
    NSUInteger *row=calloc(2*(m+1),sizeof(NSUInteger)),*now=row,*next=row+m+1;
    for(NSUInteger i=n;i-->0;){for(NSUInteger j=m;j-->0;)now[j]=a[i]==b[j]?next[j+1]+1:MAX(next[j],now[j+1]);NSUInteger *swap=now;now=next;next=swap;now[m]=0;}
    NSUInteger result=next[0];free(row);return result;
}
// 文言：置词于页，以验原位之法。汉语：按位置摆放的词，用于检验“原位仍在”规则；所有词同在一页，宽 40pt。
typedef struct {uint64_t key;CGFloat x,y;} Placed;
static void Compose(Placed *out,const Placed *a,NSUInteger na,const Placed *b,NSUInteger nb,const Placed *c,NSUInteger nc,CGFloat rise){
    memcpy(out,a,na*sizeof(Placed));memcpy(out+na,b,nb*sizeof(Placed));memcpy(out+na+nb,c,nc*sizeof(Placed));
    for(NSUInteger k=0;k<na+nb+nc;k++)out[k].y+=rise;
}
static void Place(const Placed *was,NSUInteger n,const Placed *now,NSUInteger m,NSUInteger *linear,NSUInteger *deleted,NSUInteger *added){
    uint64_t *a=malloc(n*8),*b=malloc(m*8);uint32_t *pageA=calloc(n,4),*pageB=calloc(m,4);uint8_t *da=malloc(n),*db=malloc(m);
    for(NSUInteger i=0;i<n;i++)a[i]=was[i].key;
    for(NSUInteger j=0;j<m;j++)b[j]=now[j].key;
    DiffBox box=^NSRect(BOOL inNew,NSUInteger word){const Placed *w=(inNew?now:was)+word;return NSMakeRect(w->x,w->y,40,12);};
    DiffKeys(a,n,b,m,da,db);*linear=Count(da,n);DiffCancelMoves(a,pageA,n,b,pageB,m,da,db,box);
    *deleted=Count(da,n);*added=Count(db,m);free(a);free(b);free(pageA);free(pageB);free(da);free(db);
}
// Each line of a page is one text range, as PDFKit reports lines. ‹…› encloses the characters of a margin number.
static NSString *Plain(NSString *source){return [[source stringByReplacingOccurrencesOfString:@"‹" withString:@""] stringByReplacingOccurrencesOfString:@"›" withString:@""];}
static NSData *TokensAs(NSArray<NSString *> *pages,BOOL stretched){
    TestWords *words=[TestWords new];words.stretched=stretched;PDFDocument *document=[PDFDocument new];PDFPage *page=[PDFPage new];
    [pages enumerateObjectsUsingBlock:^(NSString *source,NSUInteger index,BOOL *stop){
        NSMutableString *text=[NSMutableString new];NSMutableIndexSet *margin=[NSMutableIndexSet new];BOOL inside=NO;
        for(NSUInteger i=0;i<source.length;i++){
            unichar c=[source characterAtIndex:i];if(c==0x2039||c==0x203A){inside=c==0x2039;continue;}
            if(inside)[margin addIndex:text.length];[text appendFormat:@"%C",c];
        }
        words.text=text;words.margin=margin;NSUInteger start=0;CGFloat y=700;
        while(start<text.length){
            NSRange end=[text rangeOfString:@"\n" options:0 range:NSMakeRange(start,text.length-start)];NSUInteger next=end.location==NSNotFound?text.length:end.location+1;
            TestLine *line=[[TestLine alloc]initWithDocument:document];line.range=NSMakeRange(start,next-start);
            [words addLine:line page:page index:index text:text box:NSMakeRect(72,y,400,12)];start=next;y-=12;
        }
    }];
    return [words finish];
}
static NSData *Tokens(NSArray<NSString *> *pages){return TokensAs(pages,NO);}
// One page whose lines are given by their character ranges, which may overlap or come out of order as PDFKit's do.
static NSData *TokensIn(NSString *text,NSIndexSet *margin,NSIndexSet *merged,const NSRange *ranges,NSUInteger count){
    TestWords *words=[TestWords new];words.text=text;words.margin=margin;words.merged=merged;PDFDocument *document=[PDFDocument new];PDFPage *page=[PDFPage new];
    for(NSUInteger i=0;i<count;i++){TestLine *line=[[TestLine alloc]initWithDocument:document];line.range=ranges[i];[words addLine:line page:page index:0 text:text box:NSMakeRect(72,700-12.0*i,400,12)];}
    return [words finish];
}
// Runs as [page, start, length], without their vertical extent.
static NSArray *Spans(NSArray<NSArray<NSNumber *> *> *runs){NSMutableArray *out=[NSMutableArray new];for(NSArray *run in runs)[out addObject:[run subarrayWithRange:NSMakeRange(0,3)]];return out;}
static NSString *Marked(NSArray<NSString *> *pages,NSData *tokens,NSData *flags){
    const DiffToken *t=tokens.bytes;const uint8_t *f=flags.bytes;NSMutableArray *out=[NSMutableArray new];
    for(NSUInteger i=0;i<flags.length;i++)if(f[i])[out addObject:[Plain(pages[t[i].page]) substringWithRange:NSMakeRange(t[i].loc,t[i].len)]];
    return [out componentsJoinedByString:@" "];
}
// 文言：置词于页与行，以验完整之较。汉语：带页和位置的词，用于检验完整的比较流程 DiffAlign；同一行的词 y 相同，行的上缘取 y+12，每个词宽 40pt。
typedef struct {uint64_t key;uint32_t page;CGFloat x,y;} Laid;
static void Align(const Laid *was,NSUInteger n,const Laid *now,NSUInteger m,BOOL boxes,NSArray<NSString *> *textA,NSArray<NSString *> *textB,uint8_t *da,uint8_t *db){
    uint64_t *a=malloc((n+1)*8),*b=malloc((m+1)*8);uint32_t *pa=malloc((n+1)*4),*pb=malloc((m+1)*4);float *ta=malloc((n+1)*4),*tb=malloc((m+1)*4);
    for(NSUInteger i=0;i<n;i++){a[i]=was[i].key;pa[i]=was[i].page;ta[i]=(float)was[i].y+12;}
    for(NSUInteger j=0;j<m;j++){b[j]=now[j].key;pb[j]=now[j].page;tb[j]=(float)now[j].y+12;}
    DiffBox box=boxes?^NSRect(BOOL inNew,NSUInteger word){const Laid *w=(inNew?now:was)+word;return NSMakeRect(w->x,w->y,40,12);}:nil;
    DiffText text=textA?^NSString *(BOOL inNew,NSUInteger word){return (inNew?textB:textA)[word];}:nil;
    DiffAlign(a,pa,ta,n,b,pb,tb,m,da,db,box,text,NULL);
    free(a);free(b);free(pa);free(pb);free(ta);free(tb);
}
// Words given as text, all on one line; the marked words of each side come back joined by spaces.
static NSString *Reworded(NSArray<NSString *> *was,NSArray<NSString *> *now,BOOL withText){
    Laid *a=malloc((was.count+1)*sizeof(Laid)),*b=malloc((now.count+1)*sizeof(Laid));uint8_t *da=calloc(was.count+1,1),*db=calloc(now.count+1,1);
    for(NSUInteger i=0;i<was.count;i++)a[i]=(Laid){DiffHash(was[i]),0,50+40*i,500};
    for(NSUInteger j=0;j<now.count;j++)b[j]=(Laid){DiffHash(now[j]),0,50+40*j,500};
    Align(a,was.count,b,now.count,NO,withText?was:nil,withText?now:nil,da,db);
    NSMutableArray *gone=[NSMutableArray new],*come=[NSMutableArray new];
    for(NSUInteger i=0;i<was.count;i++)if(da[i])[gone addObject:was[i]];
    for(NSUInteger j=0;j<now.count;j++)if(db[j])[come addObject:now[j]];
    free(a);free(b);free(da);free(db);
    return [NSString stringWithFormat:@"%@|%@",[gone componentsJoinedByString:@" "],[come componentsJoinedByString:@" "]];
}
// Pages as lines with their left edge and height on the page, @[text, x, y]; each is one line as PDFKit reports it.
static NSData *TokensAt(NSArray<NSArray<NSArray *> *> *pages){
    TestWords *words=[TestWords new];PDFDocument *document=[PDFDocument new];PDFPage *page=[PDFPage new];
    [pages enumerateObjectsUsingBlock:^(NSArray<NSArray *> *lines,NSUInteger index,BOOL *stop){
        NSMutableString *text=[NSMutableString new];NSMutableArray<NSValue *> *ranges=[NSMutableArray new];
        for(NSArray *line in lines){[ranges addObject:[NSValue valueWithRange:NSMakeRange(text.length,[line[0] length]+1)]];[text appendFormat:@"%@\n",line[0]];}
        words.text=text;words.margin=[NSIndexSet new];
        [lines enumerateObjectsUsingBlock:^(NSArray *line,NSUInteger k,BOOL *end){
            TestLine *one=[[TestLine alloc]initWithDocument:document];one.range=ranges[k].rangeValue;
            [words addLine:one page:page index:index text:text box:NSMakeRect([line[1] doubleValue],[line[2] doubleValue],200,12)];
        }];
    }];
    return [words finish];
}
int main(void){@autoreleasepool{
    uint64_t one[]={1,2,3,4,5},inserted[]={1,2,9,3,4,5},removed[]={1,2,4,5},replaced[]={1,2,8,9,4,5};uint8_t da[8],db[8];
    DiffKeys(one,5,one,5,da,db);Check(!Count(da,5)&&!Count(db,5),@"identical sequences have no changes");
    DiffKeys(one,5,inserted,6,da,db);Check(!Count(da,5)&&Count(db,6)==1&&db[2],@"an inserted word is marked only in the new version");
    DiffKeys(one,5,removed,4,da,db);Check(Count(da,5)==1&&da[2]&&!Count(db,4),@"a removed word is marked only in the old version");
    DiffKeys(one,5,replaced,6,da,db);Check(Count(da,5)==1&&da[2]&&Count(db,6)==2&&db[2]&&db[3],@"a replaced word is marked on both sides");
    DiffKeys(one,0,one,5,da,db);Check(Count(db,5)==5,@"an empty old version marks everything as added");

    srandom(7);BOOL valid=YES,optimal=YES;
    for(int trial=0;trial<400;trial++){
        uint64_t a[60],b[60];uint8_t x[60],y[60];NSUInteger n=random()%60,m=random()%60;
        for(NSUInteger i=0;i<n;i++)a[i]=random()%6;for(NSUInteger j=0;j<m;j++)b[j]=random()%6;
        DiffKeys(a,n,b,m,x,y);valid&=Consistent(a,n,b,m,x,y);optimal&=n-Count(x,n)==Common(a,n,b,m);
    }
    Check(valid,@"random small inputs keep equal unmarked words");Check(optimal,@"random small inputs keep a longest common subsequence");

    // 60,000 distinct words: one 20,000-word block removed, two words replaced, three inserted.
    NSUInteger n=60000,m=0;uint64_t *a=malloc(n*8),*b=malloc((n+8)*8);uint8_t *x=malloc(n),*y=malloc(n+8);
    for(NSUInteger i=0;i<n;i++){a[i]=1000+i;if(i>=20000&&i<40000)continue;if(i==55000){b[m++]=7;b[m++]=8;b[m++]=9;}b[m++]=i==5000||i==50000?5+i:a[i];}
    DiffKeys(a,n,b,m,x,y);
    Check(Consistent(a,n,b,m,x,y)&&Count(x,n)==20002&&Count(y,m)==5,@"a large removed block with scattered edits is found exactly");
    Check(x[20000]&&x[39999]&&x[5000]&&!x[19999]&&!x[40000]&&y[55000-20000]&&y[55002-20000],@"the marks fall on the changed words");
    for(NSUInteger i=0;i<n;i++)a[i]=b[i]=i%7;
    DiffKeys(a,n,b,n,x,y);Check(!Count(x,n)&&!Count(y,n),@"identical repetitive text has no changes");
    m=0;for(NSUInteger i=1;i<n;i++)b[m++]=a[i];b[m++]=a[0];
    DiffKeys(a,n,b,m,x,y);Check(Consistent(a,n,b,m,x,y),@"large text without unique words still yields equal unmarked words");
    for(NSUInteger i=0;i<n;i++)a[i]=b[i]=1000+i;m=n;
    for(NSUInteger i=300;i<n;i+=1100)b[i]=3+i;
    DiffKeys(a,n,b,m,x,y);Check(Consistent(a,n,b,m,x,y)&&Count(x,n)==55&&Count(y,m)==55,@"scattered replacements in a long text are each marked once");
    free(a);free(b);free(x);free(y);

    // A line moves from the foot of page 0 to the head of page 1, past a footer and a header.
    uint64_t oldKeys[]={1,2,3,100,101,4,5},newKeys[]={1,2,100,101,3,4,5};uint32_t oldPages[]={0,0,0,0,1,1,1},newPages[]={0,0,0,1,1,1,1};
    DiffKeys(oldKeys,7,newKeys,7,da,db);Check(Count(da,7)==1&&da[2]&&Count(db,7)==1&&db[4],@"a linear comparison marks text moved past page furniture");
    DiffCancelMoves(oldKeys,oldPages,7,newKeys,newPages,7,da,db,nil);Check(!Count(da,7)&&!Count(db,7),@"text that only moved across a page break is not a change");
    // The furniture is shorter than the moved text, so the furniture is what the comparison marks.
    uint64_t longOld[]={1,2,3,30,31,100,4,5},longNew[]={1,2,100,3,30,31,4,5};uint32_t longOldPages[]={0,0,0,0,0,1,1,1},longNewPages[]={0,0,1,1,1,1,1,1};
    DiffKeys(longOld,8,longNew,8,da,db);Check(da[5]&&db[2],@"a short header is marked when a longer passage crosses it");
    DiffCancelMoves(longOld,longOldPages,8,longNew,longNewPages,8,da,db,nil);Check(!Count(da,8)&&!Count(db,8),@"a header crossed by moved text is not a change");
    uint64_t moveOld[]={1,2,3,4,5,6},moveNew[]={1,3,4,5,2,6};uint32_t samePage[]={0,0,0,0,0,0};
    DiffKeys(moveOld,6,moveNew,6,da,db);DiffCancelMoves(moveOld,samePage,6,moveNew,samePage,6,da,db,nil);
    Check(Count(da,6)==1&&da[1]&&Count(db,6)==1&&db[4],@"a word moved within one page stays marked");
    uint64_t editOld[]={1,2,3,100,4,5},editNew[]={1,9,100,3,4,5};uint32_t editOldPages[]={0,0,0,1,1,1},editNewPages[]={0,0,1,1,1,1};
    DiffKeys(editOld,6,editNew,6,da,db);DiffCancelMoves(editOld,editOldPages,6,editNew,editNewPages,6,da,db,nil);
    Check(Count(da,6)==1&&da[1]&&Count(db,6)==1&&db[1],@"an edit next to moved text stays marked while the move is cancelled");
    // A proof table split by a page break: PDFKit reports its cells in another order once the break moves.
    uint64_t tableOld[]={1,2,10,11,12,13,14,15,3,4},tableNew[]={1,2,13,14,15,12,10,11,3,4};uint32_t tableOldPages[]={0,0,0,0,1,1,1,1,1,1},tableNewPages[]={0,0,1,1,1,1,1,1,1,1};uint8_t ta[10],tb[10];
    DiffKeys(tableOld,10,tableNew,10,ta,tb);Check(Count(ta,10)==3&&Count(tb,10)==3,@"a linear comparison marks cells reported in another order");
    DiffCancelMoves(tableOld,tableOldPages,10,tableNew,tableNewPages,10,ta,tb,nil);
    Check(Count(ta,10)==1&&ta[4]&&Count(tb,10)==1&&tb[5],@"words reordered across a moved page break are not changes; a word reordered within its page stays marked");
    // A rule figure whose fragments PDFKit reports in another order, on a page that now lies 30pt lower:
    // every word stands where it stood. The repeated word is matched crosswise by the comparison.
    Placed above[]={{101,50,500},{102,100,500},{103,150,500},{104,200,500},{105,250,500}},below[]={{106,50,300},{107,100,300},{108,150,300},{109,200,300},{110,250,300}};
    Placed figure[]={{7,50,400},{8,100,400},{7,50,380},{9,100,380}},reported[]={{7,50,380},{9,100,380},{7,50,400},{8,100,400}},swapped[]={{7,50,400},{9,100,400},{7,50,380},{8,100,380}};
    Placed laidOld[14],laidNew[14];NSUInteger linear,gone,come;
    Compose(laidOld,above,5,figure,4,below,5,0);Compose(laidNew,above,5,reported,4,below,5,-30);
    Place(laidOld,14,laidNew,14,&linear,&gone,&come);
    Check(linear==2&&!gone&&!come,@"words reported in another order but standing in the same place are not changes");
    Compose(laidNew,above,5,swapped,4,below,5,0);Place(laidOld,14,laidNew,14,&linear,&gone,&come);
    Check(linear==2&&gone==2&&come==2,@"words that really changed places within a page stay marked");
    // One of two identical lines is deleted and the text below moves up: the other line now stands in its place.
    Placed head[]={{101,50,500}},twice[]={{5,50,400},{6,100,400},{5,50,380},{6,100,380}},once[]={{5,50,400},{6,100,400}};
    Placed foot[]={{111,50,360},{112,100,360},{113,150,360},{114,200,360},{115,250,360},{116,300,360},{117,350,360},{118,400,360},{119,450,360}},raised[9];
    for(int k=0;k<9;k++){raised[k]=foot[k];raised[k].y+=20;}
    Compose(laidOld,head,1,twice,4,foot,9,0);Compose(laidNew,head,1,once,2,raised,9,0);
    Place(laidOld,14,laidNew,12,&linear,&gone,&come);
    Check(linear==2&&gone==2&&!come,@"a deleted line stays marked when an identical line moves into its place");
    // The same word far away is another occurrence, not a move.
    uint64_t *farOld=malloc(1000*8),*farNew=malloc(1000*8);uint32_t *farOldPages=malloc(1000*4),*farNewPages=malloc(1000*4);uint8_t *fa=malloc(1000),*fb=malloc(1000);
    for(NSUInteger k=0;k<1000;k++){farOld[k]=farNew[k]=100+k;farOldPages[k]=farNewPages[k]=(uint32_t)(k/250);}
    farOld[20]=7;farNew[20]=8;farOld[900]=8;farNew[900]=7;
    DiffKeys(farOld,1000,farNew,1000,fa,fb);DiffCancelMoves(farOld,farOldPages,1000,farNew,farNewPages,1000,fa,fb,nil);
    Check(Count(fa,1000)==2&&Count(fb,1000)==2,@"the same word deleted and added far apart stays marked");
    free(farOld);free(farNew);free(farOldPages);free(farNewPages);free(fa);free(fb);

    Check([DiffWord(@"higher-order") isEqual:@"higherorder"]&&[DiffWord(@"-") isEqual:@"-"]&&[DiffWord(@"é") isEqual:@"é"],@"words compare without hyphens and in composed form");
    Check(DiffDigits(@"120")&&!DiffDigits(@"12.")&&!DiffDigits(@"")&&!DiffDigits(@"1a"),@"only pure digit strings count as numbers");

    // Margin line numbers shift and the paragraph rebreaks; one word is added and one removed.
    NSArray *before=@[@"7\nThe represen-\n8\ntation of higher-\n9\norder terms is old\n3\n"];
    NSArray *after=@[@"7\nA note.\n8\nThe representation of\n9\nhigher-order terms is\n10\nnew\n4\n"];
    NSData *oldTokens=Tokens(before),*newTokens=Tokens(after);NSDictionary *diff=DiffCompute(oldTokens,newTokens,nil,nil);
    Check([Marked(before,oldTokens,diff[@"old"]) isEqual:@"old"]&&[diff[@"deleted"] isEqual:@1],@"line numbers and rebroken hyphenated words are not deletions");
    Check([Marked(after,newTokens,diff[@"new"]) isEqual:@"A note. new"]&&[diff[@"added"] isEqual:@3],@"line numbers and rebroken hyphenated words are not additions");
    diff=DiffCompute(Tokens(@[@"The represen-\n8\ntation holds\n"]),newTokens=Tokens(@[@"The description holds\n"]),nil,nil);
    NSArray *split=@[@"The represen-\n8\ntation holds\n"];
    Check([Marked(split,Tokens(split),diff[@"old"]) isEqual:@"represen- tation"]&&[diff[@"deleted"] isEqual:@1],@"both halves of a changed hyphenated word are marked as one word");
    // PDFKit may instead put each margin number at the head of its text line, set apart from the text.
    before=@[@"‹7› The represen-\n‹8› tation of higher-\n‹9› order terms is old\n3\n"];after=@[@"‹7› A note.\n‹8› The representation of\n‹9› higher-order terms is\n‹10› new\n4\n"];
    oldTokens=Tokens(before);newTokens=Tokens(after);diff=DiffCompute(oldTokens,newTokens,nil,nil);
    Check([Marked(before,oldTokens,diff[@"old"]) isEqual:@"old"]&&[Marked(after,newTokens,diff[@"new"]) isEqual:@"A note. new"],@"margin numbers at the head of text lines are not changes either");
    // Or glue the number to the last word of its line and report it stretched across the line.
    before=@[@"The represen-‹7›\ntation of higher-‹8›\norder terms is old‹9›\n3\n"];after=@[@"A note.‹7›\nThe representation of‹8›\nhigher-order terms is‹9›\nnew‹10›\n4\n"];
    oldTokens=TokensAs(before,YES);newTokens=TokensAs(after,YES);diff=DiffCompute(oldTokens,newTokens,nil,nil);
    Check([Marked(before,oldTokens,diff[@"old"]) isEqual:@"old"]&&[Marked(after,newTokens,diff[@"new"]) isEqual:@"A note. new"],@"margin numbers glued to the last word of a line are not changes");
    // The character beside a glued number has no reliable position: it is left out of the highlight, which ends there.
    after=@[@"see alpha beta‹7›\ngamma delta\n"];newTokens=TokensAs(after,YES);diff=DiffCompute(Tokens(@[@"see\n"]),newTokens,nil,nil);
    NSArray *expected=@[@[@0,@4,@9],@[@0,@16,@11]];
    Check([Spans(DiffRuns(newTokens,diff[@"new"])) isEqual:expected]&&[diff[@"added"] isEqual:@4],@"a highlight stops before the character that touches a glued margin number");
    before=@[@"Chapter 4‹748›\nopens here ‹749›\n"];after=@[@"Chapter 4‹751›\nopens here ‹752›\n"];
    diff=DiffCompute(TokensAs(before,YES),TokensAs(after,YES),nil,nil);
    Check([diff[@"deleted"] isEqual:@0]&&[diff[@"added"] isEqual:@0],@"a margin number glued to a number of the text is not a change");
    before=@[@"see the word1\nand more text\n"];after=@[@"see the word2\nand more text\n"];
    oldTokens=Tokens(before);newTokens=Tokens(after);diff=DiffCompute(oldTokens,newTokens,nil,nil);
    Check([Marked(before,oldTokens,diff[@"old"]) isEqual:@"word1"]&&[Marked(after,newTokens,diff[@"new"]) isEqual:@"word2"],@"a footnote mark that touches its word is still compared");
    after=@[@"2 apples and 3 pears\nwere bought in\n2024 by them\n"];before=@[@"4 apples and 3 pears\nwere bought in\n2023 by them\n"];
    oldTokens=Tokens(before);newTokens=Tokens(after);diff=DiffCompute(oldTokens,newTokens,nil,nil);
    Check([Marked(before,oldTokens,diff[@"old"]) isEqual:@"4 2023"]&&[Marked(after,newTokens,diff[@"new"]) isEqual:@"2 2024"],@"a number that opens a line of prose is still compared");
    // A word broken across pages continues only with a lowercase fragment.
    diff=DiffCompute(Tokens(@[@"some represen-\n1\n",@"tation here\n"]),Tokens(@[@"some representation\n1\n",@"here\n"]),nil,nil);
    Check([diff[@"deleted"] isEqual:@0]&&[diff[@"added"] isEqual:@0],@"a word hyphenated across a page break equals the unbroken word");
    diff=DiffCompute(Tokens(@[@"some pre-\n1\n",@"Header text\n"]),Tokens(@[@"some pre-\n1\n",@"Header text\n"]),nil,nil);
    const DiffToken *t=Tokens(@[@"some pre-\n1\n",@"Header text\n"]).bytes;
    Check(!t[3].flags&&t[2].flags==DiffIgnored&&[diff[@"added"] isEqual:@0],@"a header on the next page does not continue a hyphenated word");
    // Odd and even pages carry different headers; one inserted page makes every later page change its header.
    NSArray *old=@[@"Paper Title\nalpha one\nFoot note\n",@"Author Names\nbeta two\nFoot note\n",@"Paper Title\ngamma three\nFoot note\n",@"Author Names\ndelta four\nFoot note\n",@"Paper Title\nepsilon five\nFoot note\n",@"Author Names\nzeta six\nFoot note\n"];
    NSArray *now=@[old[0],@"Author Names\nbrand new page\nFoot note\n",@"Paper Title\nbeta two\nFoot note\n",@"Author Names\ngamma three\nFoot note\n",@"Paper Title\ndelta four\nFoot note\n",@"Author Names\nepsilon five\nFoot note\n",@"Paper Title\nzeta six\nFoot note\n"];
    oldTokens=Tokens(old);newTokens=Tokens(now);diff=DiffCompute(oldTokens,newTokens,nil,nil);
    Check([diff[@"deleted"] isEqual:@0]&&[Marked(now,newTokens,diff[@"new"]) isEqual:@"brand new page"],@"headers and footers repeated on three pages are not compared, so alternating headers do not show as changes");
    const DiffToken *furniture=oldTokens.bytes;
    Check(furniture[0].flags==DiffIgnored&&furniture[1].flags==DiffIgnored&&!furniture[2].flags&&furniture[4].flags==DiffIgnored,@"the repeated top and bottom lines are the ones left out");
    old=@[@"Same Start\nalpha one\n",@"Same Start\nbeta two\n"];now=@[@"Other Head\nalpha one\n",@"Other Head\nbeta two\n"];
    diff=DiffCompute(Tokens(old),Tokens(now),nil,nil);
    Check([diff[@"deleted"] isEqual:@4]&&[diff[@"added"] isEqual:@4],@"a top line shared by only two pages is still compared");
    // A word hyphenated across a page break continues after the header of the next page.
    old=@[@"Paper Title\nsome represen-\n",@"Paper Title\ntation here\n",@"Paper Title\nmore\n"];now=@[@"Paper Title\nsome representation\n",@"Paper Title\nhere\n",@"Paper Title\nmore\n"];
    diff=DiffCompute(Tokens(old),Tokens(now),nil,nil);
    Check([diff[@"deleted"] isEqual:@0]&&[diff[@"added"] isEqual:@0],@"a hyphenated word continues past a running header");
    // Adjacent changed words on one page form one highlight; an ignored number between them splits it.
    after=@[@"one two\nthree\n12\nfour\n",@"five\n"];newTokens=Tokens(after);diff=DiffCompute([NSData data],newTokens,nil,nil);
    expected=@[@[@0,@0,@13],@[@0,@17,@4],@[@1,@0,@4]];
    Check([Spans(DiffRuns(newTokens,diff[@"new"])) isEqual:expected],@"adjacent changed words merge into one highlight per page, split at margin numbers");
    // A run reports the lines it covers: the harness sets lines 12pt apart, the first with its top at 712.
    after=@[@"one two\nthree\nfour five\n"];newTokens=Tokens(after);diff=DiffCompute(Tokens(@[@"one five\n"]),newTokens,nil,nil);
    NSArray<NSArray<NSNumber *> *> *extent=DiffRuns(newTokens,diff[@"new"]);
    Check(extent.count==1&&[extent[0][3] isEqual:@712]&&[extent[0][4] isEqual:@676]&&[Spans(extent) isEqual:(@[@[@0,@4,@14]])],@"a run reports the top of its first line and the bottom of its last");
    // Sets of changes: ranges on one page that lie within 30pt of each other form one set; sets run by page, then from the top down.
    NSArray *marks=@[@[@2,@300,@288,@YES],@[@0,@700,@688,@NO],@[@0,@650,@638,@NO],@[@0,@684,@672,@YES],@[@0,@500,@488,@NO],@[@2,@330,@318,@NO]];
    NSArray<NSDictionary *> *sets=DiffSets(marks);
    NSArray *wanted=@[@{@"page":@0,@"top":@700,@"bottom":@638,@"added":@2,@"deleted":@1},@{@"page":@0,@"top":@500,@"bottom":@488,@"added":@1,@"deleted":@0},@{@"page":@2,@"top":@330,@"bottom":@288,@"added":@1,@"deleted":@1}];
    Check([sets isEqual:wanted],@"nearby changes on a page form one set, ordered by page and from the top down");
    Check(!DiffSets(@[]).count&&DiffSets(@[@[@1,@100,@90,@NO],@[@1,@59,@50,@NO]]).count==2&&DiffSets(@[@[@1,@100,@90,@NO],@[@1,@60,@50,@NO]]).count==1,@"changes more than 30pt apart are separate sets");
    // 并排对照：删除的范围带着它在旧版中的页与上缘；以删除开头的一处记下它。
    NSArray<NSDictionary *> *held=DiffSets(@[@[@2,@300,@288,@YES,@1,@520],@[@2,@280,@270,@NO],@[@2,@100,@90,@NO],@[@2,@100,@88,@YES,@1,@130]]);
    Check(held.count==2&&[held[0][@"otherPage"] isEqual:@1]&&[held[0][@"otherTop"] isEqual:@520]&&[held[1][@"otherPage"] isEqual:@1]&&[held[1][@"otherTop"] isEqual:@130]&&[held[1][@"added"] isEqual:@1]&&[held[1][@"deleted"] isEqual:@1],@"a set that begins with deleted text remembers where that text is in the earlier version");
    Check(!DiffSets(@[@[@2,@300,@288,@NO],@[@2,@280,@270,@YES,@1,@500]])[0][@"otherPage"]&&!sets[0][@"otherPage"],@"a set that begins with added text does not");
    // PDFKit lets the line of a display that begins with ↦ start on the last character of the line before it. At the top of a page that
    // line is a margin number, so its last digit would be read again, as a word of the display line, and change with the numbering.
    NSData *(^display)(NSString *)=^NSData *(NSString *number){
        NSString *text=[number stringByAppendingString:@"\n→ alpha beta\nplain text\n"];NSUInteger digits=number.length;
        NSRange ranges[]={NSMakeRange(0,digits+1),NSMakeRange(digits-1,15),NSMakeRange(digits+14,11)};
        return TokensIn(text,[NSIndexSet indexSetWithIndexesInRange:NSMakeRange(0,digits)],[NSIndexSet indexSetWithIndexesInRange:NSMakeRange(digits-1,3)],ranges,3);
    };
    diff=DiffCompute(display(@"4011"),display(@"4005"),nil,nil);
    Check([diff[@"deleted"] isEqual:@0]&&[diff[@"added"] isEqual:@0],@"a line that starts on the last digit of a margin number does not read that digit as a word");
    NSData *shared=display(@"4005");const DiffToken *read=shared.bytes;
    Check(shared.length/sizeof(DiffToken)==6&&read[0].flags==DiffIgnored&&read[1].loc==5&&read[1].len==1&&!read[1].flags,@"characters shared by two lines are read once, with the earlier line");
    NSRange apart[]={NSMakeRange(10,6),NSMakeRange(0,10)};
    Check(TokensIn(@"one two) \nthree\n",[NSIndexSet new],[NSIndexSet new],apart,2).length/sizeof(DiffToken)==3,@"lines reported out of order are all read");
    // 文言：成段而移。汉语：整段移动。页末的一段越过一整页的图移到其后一页的页首：图比 DiffMoveWindow 长，逐词的换页规则够不着。
    {
    Laid *was=malloc(6000*sizeof(Laid)),*now=malloc(6000*sizeof(Laid));uint8_t *wa=malloc(6000),*wb=malloc(6000);
    NSUInteger (^passage)(NSUInteger,NSUInteger)=^NSUInteger(NSUInteger moved,NSUInteger figure){
        NSUInteger n=0,m=0;
        for(NSUInteger k=0;k<50;k++){was[n++]=(Laid){1000+k,0,50,700};now[m++]=(Laid){1000+k,0,50,700};}
        for(NSUInteger k=0;k<moved;k++)was[n++]=(Laid){2000+k,0,50,100};
        for(NSUInteger k=0;k<figure;k++){was[n++]=(Laid){10000+k,1,50,400};now[m++]=(Laid){10000+k,1,50,400};}
        for(NSUInteger k=0;k<moved;k++)now[m++]=(Laid){2000+k,2,50,700};
        for(NSUInteger k=0;k<50;k++){was[n++]=(Laid){3000+k,2,50,500};now[m++]=(Laid){3000+k,2,50,480};}
        Align(was,n,now,m,NO,nil,nil,wa,wb);return Count(wa,n)*1000+Count(wb,m);
    };
    Check(passage(30,600)==0,@"a passage moved to another page past a long figure is not a change");
    Check(passage(30,300)==0,@"nor is one moved past a short figure");
    Check(passage(3,600)==3003,@"three words moved that far stay marked");
    Check(passage(30,4500)==30030,@"a passage moved further than a block may move stays marked");
    // The author moves a passage from the middle of one page to the middle of another: it touches no page break in either version.
    NSUInteger n=0,m=0;
    for(NSUInteger k=0;k<50;k++){was[n++]=(Laid){1000+k,0,50,700};now[m++]=(Laid){1000+k,0,50,700};}
    for(NSUInteger k=0;k<30;k++)was[n++]=(Laid){2000+k,0,50,500};
    for(NSUInteger k=0;k<50;k++){was[n++]=(Laid){4000+k,0,50,300};now[m++]=(Laid){4000+k,0,50,300};}
    for(NSUInteger k=0;k<600;k++){was[n++]=(Laid){10000+k,1,50,400};now[m++]=(Laid){10000+k,1,50,400};}
    for(NSUInteger k=0;k<25;k++){was[n++]=(Laid){3000+k,2,50,700};now[m++]=(Laid){3000+k,2,50,700};}
    for(NSUInteger k=0;k<30;k++)now[m++]=(Laid){2000+k,2,50,500};
    for(NSUInteger k=0;k<25;k++){was[n++]=(Laid){3100+k,2,50,300};now[m++]=(Laid){3100+k,2,50,300};}
    Align(was,n,now,m,NO,nil,nil,wa,wb);
    Check(Count(wa,n)==30&&Count(wb,m)==30,@"a passage moved from the middle of one page to the middle of another stays marked");
    // A footnote moves to the next page. One of its common words had been matched with the same word in text added before it.
    n=m=0;uint64_t note[]={2001,77,2002,2003,77,2004,2005,2006},fresh[]={4001,77,4002};
    for(NSUInteger k=0;k<50;k++){was[n++]=(Laid){1000+k,0,50,700};now[m++]=(Laid){1000+k,0,50,700};}
    for(NSUInteger k=0;k<8;k++)was[n++]=(Laid){note[k],0,50,60};
    for(NSUInteger k=0;k<3;k++)now[m++]=(Laid){fresh[k],0,50,60};
    for(NSUInteger k=0;k<600;k++){was[n++]=(Laid){10000+k,1,50,400};now[m++]=(Laid){10000+k,1,50,400};}
    for(NSUInteger k=0;k<8;k++)now[m++]=(Laid){note[k],1,50,60};
    Align(was,n,now,m,NO,nil,nil,wa,wb);
    Check(!Count(wa,n)&&Count(wb,m)==3&&wb[50]&&wb[51]&&wb[52],@"a moved footnote is recognised whole, and the word it lent to added text is marked there again");
    // After the moved block the new version adds a word that happens to equal the word that followed the block before.
    n=m=0;
    for(NSUInteger k=0;k<50;k++){was[n++]=(Laid){1000+k,0,50,700};now[m++]=(Laid){1000+k,0,50,700};}
    for(NSUInteger k=0;k<6;k++)was[n++]=(Laid){2000+k,0,50,100};
    was[n++]=(Laid){88,1,50,700};now[m++]=(Laid){88,1,50,700};
    for(NSUInteger k=0;k<600;k++){was[n++]=(Laid){10000+k,1,50,400};now[m++]=(Laid){10000+k,1,50,400};}
    for(NSUInteger k=0;k<6;k++)now[m++]=(Laid){2000+k,2,50,700};
    now[m++]=(Laid){88,2,50,680};
    for(NSUInteger k=0;k<50;k++){was[n++]=(Laid){3000+k,2,50,500};now[m++]=(Laid){3000+k,2,50,480};}
    Align(was,n,now,m,NO,nil,nil,wa,wb);
    Check(!Count(wa,n)&&Count(wb,m)==1&&wb[657]&&!wb[50],@"a word that only happens to follow the moved block is not drawn into it");
    // 文言：位未易而序异之列。汉语：同一页上，PDFKit 把表格右边的一列从页首挪到页末读出。页面下移且纵向间距伸缩：各行位移自上而下由 −28 渐变到 −31.6。
    NSUInteger (^column)(CGFloat,CGFloat,BOOL)=^NSUInteger(CGFloat lower,CGFloat aside,BOOL boxes){
        NSUInteger n=0,m=0;
        for(NSUInteger row=3;row<8;row++)for(NSUInteger k=0;k<3;k++)was[n++]=(Laid){500+row*10+k,0,300+50*k,700-20.0*row};
        for(NSUInteger row=0;row<10;row++)for(NSUInteger k=0;k<5;k++){was[n++]=(Laid){100+row*10+k,0,50+45*k,700-20.0*row};now[m++]=(Laid){100+row*10+k,0,50+45*k,700-20.0*row-28-.4*row};}
        for(NSUInteger row=3;row<8;row++)for(NSUInteger k=0;k<3;k++)now[m++]=(Laid){500+row*10+k,0,300+50*k+aside,700-20.0*row-28-.4*row-lower};
        Align(was,n,now,m,boxes,nil,nil,wa,wb);return Count(wa,n)*1000+Count(wb,m);
    };
    Check(column(0,0,YES)==0,@"a column read in another order that stands in place is not a change");
    Check(column(40,0,YES)==15015,@"a column that really moved down its page stays marked");
    Check(column(0,60,YES)==15015,@"a column that moved sideways stays marked");
    Check(column(0,0,NO)==15015,@"without positions a block on the same page stays marked");
    // Two section numbers that PDFKit read first on the page in one version and beside their titles in the other, 500 words later.
    n=m=0;was[n++]=(Laid){9001,0,20,220};was[n++]=(Laid){9002,0,20,200};
    for(NSUInteger row=0;row<27;row++){
        if(row>=24&&row<26)now[m++]=(Laid){9001+row-24,0,20,700-20.0*row-10};
        for(NSUInteger k=0;k<20;k++){was[n++]=(Laid){100+row*20+k,0,50+25*k,700-20.0*row};now[m++]=(Laid){100+row*20+k,0,50+25*k,700-20.0*row-10};}
    }
    Align(was,n,now,m,YES,nil,nil,wa,wb);
    Check(!Count(wa,n)&&!Count(wb,m),@"single words read far apart but standing in place are not changes");
    Align(was,n,now,m,NO,nil,nil,wa,wb);
    Check(Count(wa,n)==2&&Count(wb,m)==2,@"and stay marked when their positions are unknown");
    free(was);free(now);free(wa);free(wb);
    }
    // 文言：字同而断异。汉语：字符相同而分词不同：行末拆开而没有连字符的长串，或 PDFKit 对空格的判断不同。
    Check([Reworded(@[@"the",@"rules",@"(IMIT",@")(PROJ)(FFD)",@"strictly"],@[@"the",@"rules",@"(IMIT)(PROJ)(FFD)",@"strictly"],YES) isEqual:@"|"],@"a word split at a line end without a hyphen equals the whole word");
    Check([Reworded(@[@"the",@"rules",@"(IMIT",@")(PROJ)(FFD)",@"strictly"],@[@"the",@"rules",@"(IMIT)(PROJ)(FFD)",@"strictly"],NO) isEqual:@"(IMIT )(PROJ)(FFD)|(IMIT)(PROJ)(FFD)"],@"which needs the characters of the words");
    Check([Reworded(@[@"of",@"Ao",@".",@"For"],@[@"of",@"Ao.",@"For"],YES) isEqual:@"|"]&&[Reworded(@[@"type",@"Ais",@"the"],@[@"type",@"A",@"is",@"the"],YES) isEqual:@"|"],@"words that PDFKit separates in one version and joins in the other are equal");
    Check([Reworded(@[@"x",@"throughalatermodality",@"y"],@[@"x",@"through",@"a",@"later",@"modality",@"y"],YES) isEqual:@"|"],@"a sentence reported without its spaces equals its words");
    Check([Reworded(@[@"rules",@"(IMIT",@")(PROJ)",@"prunes",@"a"],@[@"rules",@"(IMIT)(PROJ)",@"applies",@"a"],YES) isEqual:@"prunes|applies"],@"a change beside a split word stays marked");
    Check([Reworded(@[@"a",@"changed",@"xy",@"z"],@[@"a",@"other",@"x",@"y",@"z"],YES) isEqual:@"changed|other"],@"equal characters at the end of a changed passage are not marked");
    Check([Reworded(@[@"a",@"foo",@"bar",@"z"],@[@"a",@"foobaz",@"z"],YES) isEqual:@"foo bar|foobaz"],@"different characters stay marked");
    // 文言：页眉必同其位。汉语：页眉页脚须在同一位置重复。三页的页首各有一个孤立的点（“≐” 上方的点），高度相同而左右不同，不是页眉。
    NSArray *(^dotted)(NSArray<NSNumber *> *)=^NSArray *(NSArray<NSNumber *> *lefts){
        NSMutableArray *pages=[NSMutableArray new];
        for(NSUInteger k=0;k<lefts.count;k++)[pages addObject:@[@[@"DRAFT",@500,@750],@[@".",lefts[k],@720],@[[NSString stringWithFormat:@"opening words of page %lu",k],@72,@700],@[[NSString stringWithFormat:@"middle words of page %lu",k],@72,@400],@[[NSString stringWithFormat:@"closing words of page %lu",k],@72,@100]]];
        return pages;
    };
    NSData *scatteredTokens=TokensAt(dotted(@[@100,@200,@300])),*stackedTokens=TokensAt(dotted(@[@200,@200,@200]));const DiffToken *scattered=scatteredTokens.bytes,*stacked=stackedTokens.bytes;
    // Each page has 17 words: the header, the dot and three lines of five.
    Check(scattered[0].flags==DiffIgnored&&scattered[17].flags==DiffIgnored&&!scattered[1].flags&&!scattered[18].flags&&!scattered[35].flags,@"a dot at the top of three pages at different places is not a running header");
    Check(stacked[1].flags==DiffIgnored&&stacked[18].flags==DiffIgnored&&stacked[35].flags==DiffIgnored&&!stacked[2].flags,@"a top line repeated at the same place on three pages still is");
    // 文言：罗马数字之页码。汉语：相邻页相续的罗马数字页码不参与比较；孤立的、不相续的或高度不同的不算页码。
    NSArray *(^numbered)(NSArray<NSString *> *,NSArray<NSNumber *> *)=^NSArray *(NSArray<NSString *> *feet,NSArray<NSNumber *> *heights){
        NSMutableArray *pages=[NSMutableArray new];
        for(NSUInteger k=0;k<feet.count;k++)[pages addObject:@[@[[NSString stringWithFormat:@"first line of page %lu",k],@72,@700],@[[NSString stringWithFormat:@"second line of page %lu",k],@72,@400],@[feet[k],@300,heights[k]]]];
        return pages;
    };
    NSData *romanTokens=TokensAt(numbered(@[@"iii",@"iv",@"v"],@[@40,@40,@40]));const DiffToken *roman=romanTokens.bytes;
    Check(roman[10].flags==DiffIgnored&&roman[21].flags==DiffIgnored&&roman[32].flags==DiffIgnored&&!roman[9].flags,@"roman page numbers that run on from page to page are not compared");
    NSData *loneTokens=TokensAt(numbered(@[@"x",@"words",@"v"],@[@40,@40,@40])),*skippingTokens=TokensAt(numbered(@[@"iii",@"v",@"viii"],@[@40,@40,@40])),*unevenTokens=TokensAt(numbered(@[@"iii",@"iv",@"v"],@[@40,@60,@80]));
    const DiffToken *lone=loneTokens.bytes,*skipping=skippingTokens.bytes,*uneven=unevenTokens.bytes;
    Check(!lone[10].flags&&!lone[32].flags&&!skipping[10].flags&&!skipping[21].flags&&!uneven[10].flags&&!uneven[21].flags,@"a lone letter, numerals that do not run on, and numerals at different heights are compared");
    Check(DiffRoman(@"iv")==4&&DiffRoman(@"IX")==9&&DiffRoman(@"xiv")==14&&DiffRoman(@"mcmxc")==1990&&!DiffRoman(@"iiii")&&!DiffRoman(@"did")&&!DiffRoman(@"Iv")&&!DiffRoman(@"vx")&&!DiffRoman(@""),@"only properly written roman numerals have a value");
    // 文言：改处滑至行首。汉语：相邻几行的后半相同，删去或新增其中一行：标记落在这一整行上，而不是上一行的后半加本行的开头。
    NSArray *rowsOld=@[@"r98 keeps its place\nr99 keeps its place\nr100 keeps its place\nr101 keeps its place\n"],*rowsNew=@[@"r98 keeps its place\nr99 keeps its place\nr101 keeps its place\n"];
    oldTokens=Tokens(rowsOld);newTokens=Tokens(rowsNew);diff=DiffCompute(oldTokens,newTokens,nil,nil);
    Check([Marked(rowsOld,oldTokens,diff[@"old"]) isEqual:@"r100 keeps its place"]&&[diff[@"added"] isEqual:@0],@"a deleted line among lines with the same ending is marked as that line");
    diff=DiffCompute(newTokens,oldTokens,nil,nil);
    Check([Marked(rowsOld,oldTokens,diff[@"new"]) isEqual:@"r100 keeps its place"]&&[diff[@"deleted"] isEqual:@0],@"and so is an added line");
    uint64_t slideKeys[]={1,5,6,2,5,6,3,5,6};uint32_t slidePages[9]={0};float slideTops[]={700,700,700,680,680,680,660,660,660};uint8_t slid[]={0,1,1,1,0,0,0,0,0},kept[]={0,0,0,1,0,0,0,0,0};
    DiffSlide(slideKeys,slidePages,slideTops,9,slid);DiffSlide(slideKeys,slidePages,slideTops,9,kept);
    Check(!slid[1]&&!slid[2]&&slid[3]&&slid[4]&&slid[5]&&Count(slid,9)==3&&kept[3]&&Count(kept,9)==1,@"a change slides only where the words allow it, onto whole lines");
    // Two equal closing braces side by side on one line: the mark stays on the one the comparison chose.
    uint64_t braceKeys[]={9,7,7,8};uint32_t bracePages[4]={0};float braceTops[]={700,680,680,660};uint8_t brace[]={0,0,1,0};
    DiffSlide(braceKeys,bracePages,braceTops,4,brace);
    Check(brace[2]&&!brace[1]&&Count(brace,4)==1,@"a change does not slide between equal words of one line");
    // 文言：两版相应之行。汉语：并排对照用的行对应：插入一行之后，其下各行对应到旧版上移一行的位置；新增的行没有对应。
    // The harness sets lines 12pt apart; the first line of a page has its top at 712.
    diff=DiffCompute(Tokens(@[@"alpha one\nbeta two\ngamma three\n",@"delta four\n"]),Tokens(@[@"alpha one\nfresh words\nbeta two\ngamma three\n",@"delta four\n"]),nil,nil);
    const DiffPair *paired=[diff[@"pairs"] bytes];
    Check([diff[@"pairs"] length]==4*sizeof(DiffPair)&&paired[0].newTop==712&&paired[0].oldTop==712&&paired[1].newTop==688&&paired[1].oldTop==700&&paired[2].newTop==676&&paired[2].oldTop==688&&paired[3].newPage==1&&paired[3].oldPage==1&&paired[3].newTop==712,@"each line with a matched word is paired with its line in the other version");
    // A line that sits lower in the old version than the line after it would make the scrolling go back; it is left out.
    DiffPair crossed[]={{0,0,700,700},{0,0,680,300},{0,0,660,660},{0,0,640,640},{1,1,700,700}};
    NSData *chained=DiffChain([NSData dataWithBytes:crossed length:sizeof crossed]);const DiffPair *chain=chained.bytes;
    Check(chained.length==4*sizeof(DiffPair)&&chain[1].newTop==660&&chain[3].newPage==1&&!DiffChain([NSData data]).length,@"the paired lines go down both versions together");
    Check(paired[0].newTall>0&&paired[0].newTall==paired[0].oldTall,@"a pair records the height of its line");
    // 文言：锚以齐之。汉语：对齐滚动的锚点。两版间距相同处只有行的上缘；不同处在共有的空白里留 4 点，由多出内容的一版走完多出的部分。
    BOOL (^anchored)(NSData *,NSArray<NSNumber *> *)=^BOOL(NSData *found,NSArray<NSNumber *> *expected){
        const double *v=found.bytes;if(found.length!=expected.count*sizeof(double))return NO;
        for(NSUInteger k=0;k<expected.count;k++)if(fabs(v[k]-expected[k].doubleValue)>1e-9)return NO;
        return YES;
    };
    double evenly[]={0,100,18,118,36,136};float twelve[]={12,12,12};
    Check(anchored(DiffScrollAnchors(evenly,twelve,3,4),@[@0,@100,@18,@118,@36,@136])&&!DiffScrollAnchors(evenly,twelve,0,4).length,@"lines equally far apart in both versions are anchored by their tops alone");
    // Three lines inserted in the new version between two lines 18pt apart: both versions run together for 13pt
    // (the line and half of the space under it, less 2pt), the new version then crosses the insertion while the old one moves 4pt.
    double widened[]={0,0,72,18};
    Check(anchored(DiffScrollAnchors(widened,twelve,2,4),@[@0,@0,@13,@13,@71,@17,@72,@18]),@"an insertion is crossed while the other version waits in the space between its two lines");
    double narrowed[]={0,0,18,72};
    Check(anchored(DiffScrollAnchors(narrowed,twelve,2,4),@[@0,@0,@13,@13,@17,@71,@18,@72]),@"and so is a deletion, the other way round");
    // The end of a chapter leaves 300pt in one version and 601pt in the other: the first half of the shared space follows the line above, the second half the heading below.
    double blank[]={0,0,300,601};
    Check(anchored(DiffScrollAnchors(blank,twelve,2,4),@[@0,@0,@154,@154,@158,@459,@300,@601]),@"unequal empty space is made up in its middle");
    // Lines that touch leave no space under the line: the 4pt are the last ones before the next line.
    double tight[]={0,0,72,13},close[]={0,0,40,3};
    Check(anchored(DiffScrollAnchors(tight,twelve,2,4),@[@0,@0,@9,@9,@72,@13])&&anchored(DiffScrollAnchors(close,twelve,2,4),@[@0,@0,@40,@3])&&anchored(DiffScrollAnchors(widened,NULL,2,4),@[@0,@0,@7,@7,@65,@11,@72,@18]),@"tight lines, lines closer than the 4pt, and pairs without a height are handled");
    Check(sizeof(DiffToken)==24,@"a word takes 24 bytes");
    printf("{\"passed\":%d}\n",Passed);
}}
