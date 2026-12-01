/* Only links present in the displayed body may authorize a span search. */
#include "span_link_anchor.h"
#include <assert.h>
#include <stdint.h>

int main(void)
{
    const uint16_t body[] = {'<','a',' ','h','r','e','f','=','"','a','&','a','m','p',';','b','"',
                             '>','x','<','/','a','>'};
    const uint16_t allowed[] = {'a','&','b'};
    const uint16_t absent[] = {'o','t','h','e','r'};
    const uint16_t unsafe[] = {'a',':','b'};
    assert(span_link_anchor_contains(body, sizeof(body)/sizeof(*body),
                                     allowed, sizeof(allowed)/sizeof(*allowed)) == 1);
    assert(span_link_anchor_contains(body, sizeof(body)/sizeof(*body),
                                     absent, sizeof(absent)/sizeof(*absent)) == 0);
    assert(span_link_anchor_contains(body, sizeof(body)/sizeof(*body),
                                     unsafe, sizeof(unsafe)/sizeof(*unsafe)) == 0);
    {
        const uint16_t quoted[] = {'<','a',' ','h','r','e','f','=','\'',
            'a','&','a','m','p',';','b','\'','>', 'x','<','/','a','>'};
        const uint16_t external[] = {'<','u','r','l',' ','h','r','e','f','=','"','a','&','a','m','p',';','b','"', '>'};
        const uint16_t comment[] = {'<','!','-','-',' ','<','a',' ','h','r','e','f','=','"','a','&','a','m','p',';','b','"', '>', ' ','-','-','>'};
        const uint16_t extra[] = {'<','a',' ','h','r','e','f','=','"','a','&','a','m','p',';','b','"',' ','x','=','"','1','"', '>'};
        const uint16_t mismatch[] = {'a','&','a','m','p',';','b'};
        const uint16_t malformed[] = {'<','a',' ','h','r','e','f','=','"','a','&','a','m','p',';','b','"'};
        const uint16_t dangling[] = {0xd800};
        const uint16_t colon[] = {'a',':'};
        const uint16_t slash[] = {'a','/'};
        const uint16_t backslash[] = {'a','\\'};
        const uint16_t c0[] = {'a',0x1f};
        const uint16_t del[] = {'a',0x7f};
        const uint16_t nul[] = {'a',0};
        const uint16_t c0_low[] = {'a',0x01};
        const uint16_t colon_body[] = {'<','a',' ','h','r','e','f','=','"','a',':','b','"','>'};
        const uint16_t slash_body[] = {'<','a',' ','h','r','e','f','=','"','a','/','b','"','>'};
        const uint16_t backslash_body[] = {'<','a',' ','h','r','e','f','=','"','a','\\','b','"','>'};
        const uint16_t c0_body[] = {'<','a',' ','h','r','e','f','=','"','a',0x01,'b','"','>'};
        const uint16_t del_body[] = {'<','a',' ','h','r','e','f','=','"','a',0x7f,'b','"','>'};
        const uint16_t nul_body[] = {'<','a',' ','h','r','e','f','=','"','a',0,'b','"','>'};
        const uint16_t colon_word[] = {'a',':','b'};
        const uint16_t classification[] = {0x5206,0x985e,':',0x5730,0x540d};
        const uint16_t classification_body[] = {'<','a',' ','h','r','e','f','=','"',
            0x5206,0x985e,':',0x5730,0x540d,'"','>'};
        const uint16_t bad_classification[] = {0x5206,0x985e,':',0x5730,':',0x540d};
        const uint16_t plain_colon[] = {'a',':'};
        const uint16_t prefix_only[] = {0x5206,0x985e,':'};
        const uint16_t slash_word[] = {'a','/','b'};
        const uint16_t backslash_word[] = {'a','\\','b'};
        const uint16_t c0_word[] = {'a',0x01,'b'};
        const uint16_t del_word[] = {'a',0x7f,'b'};
        const uint16_t nul_word[] = {'a',0,'b'};
        const uint16_t body_lone_high[] = {'x',0xd800};
        const uint16_t body_lone_low[] = {'x',0xdc00};
        const uint16_t anchor_then_lone_high[] = {'<','a',' ','h','r','e','f','=','"','w','o','r','d','"','>','x',0xd800};
        const uint16_t anchor_then_lone_low[] = {'<','a',' ','h','r','e','f','=','"','w','o','r','d','"','>','x',0xdc00};
        const uint16_t double_space[] = {'<','a',' ',' ','h','r','e','f','=','"','w','o','r','d','"','>'};
        const uint16_t quoted_gt[] = {'<','s','p','a','n',' ','x','=','"','>','<','a',' ','h','r','e','f','=','"','w','o','r','d','"','>','x','<','/','a','>'};
        const uint16_t merged_anchors[] = {'<','a',' ','h','r','e','f','=','"','x','>',' ','<','a',' ','h','r','e','f','=','"','w','o','r','d','"','>'};
        const uint16_t comment_dquote[] = {'<','!','-','-',' ','"',' ','-','-','>',' ','<','a',' ','h','r','e','f','=','"','w','o','r','d','"','>'};
        const uint16_t comment_squote[] = {'<','!','-','-',' ','\'',' ','-','-','>',' ','<','a',' ','h','r','e','f','=','"','w','o','r','d','"','>'};
        const uint16_t word[] = {'w','o','r','d'};
        const uint16_t uppercase[] = {'<','A',' ','h','r','e','f','=','"','w','o','r','d','"','>'};
        const uint16_t slash_name[] = {'<','a','/','h','r','e','f','=','"','w','o','r','d','"','>'};
        const uint16_t slash_upper_name[] = {'<','A','/','h','r','e','f','=','"','w','o','r','d','"','>'};
        const uint16_t slash_single_quote[] = {'<','a','/','h','r','e','f','=','\'','w','o','r','d','\'','>'};
        const uint16_t tab[] = {'<','a','\t','h','r','e','f','=','"','w','o','r','d','"','>'};
        const uint16_t newline[] = {'<','a','\n','h','r','e','f','=','"','w','o','r','d','"','>'};
        const uint16_t quoted_gt_target[] = {'<','a',' ','h','r','e','f','=','"','a','>','b','"','>'};
        const uint16_t gt_word[] = {'a','>','b'};
        uint16_t long_link[268];
        uint16_t long_word[257];
        size_t li;
        assert(span_link_anchor_contains(quoted, sizeof(quoted)/2, allowed, sizeof(allowed)/2) == 1);
        assert(span_link_anchor_contains(external, sizeof(external)/2, allowed, sizeof(allowed)/2) == 0);
        assert(span_link_anchor_contains(comment, sizeof(comment)/2, allowed, sizeof(allowed)/2) == 0);
        assert(span_link_anchor_contains(extra, sizeof(extra)/2, allowed, sizeof(allowed)/2) == 0);
        assert(span_link_anchor_contains(body, sizeof(body)/2, mismatch, sizeof(mismatch)/2) == 0);
        assert(span_link_anchor_contains(malformed, sizeof(malformed)/2, allowed, sizeof(allowed)/2) == 0);
        assert(span_link_anchor_contains(body, sizeof(body)/2, dangling, 1) == 0);
        assert(span_link_anchor_contains(body, sizeof(body)/2, colon, 2) == 0);
        assert(span_link_anchor_contains(body, sizeof(body)/2, slash, 2) == 0);
        assert(span_link_anchor_contains(body, sizeof(body)/2, backslash, 2) == 0);
        assert(span_link_anchor_contains(body, sizeof(body)/2, c0, 2) == 0);
        assert(span_link_anchor_contains(body, sizeof(body)/2, del, 2) == 0);
        assert(span_link_anchor_contains(body, sizeof(body)/2, nul, 2) == 0);
        assert(span_link_anchor_contains(body, sizeof(body)/2, c0_low, 2) == 0);
        assert(span_link_anchor_contains(colon_body, sizeof(colon_body)/2, colon_word, 3) == 0);
        assert(span_link_anchor_contains(classification_body, sizeof(classification_body)/2,
                                         classification, sizeof(classification)/2) == 1);
        assert(span_link_anchor_contains(classification_body, sizeof(classification_body)/2,
                                         bad_classification, sizeof(bad_classification)/2) == 0);
        assert(span_link_anchor_contains(classification_body, sizeof(classification_body)/2,
                                         plain_colon, sizeof(plain_colon)/2) == 0);
        assert(span_link_anchor_contains(classification_body, sizeof(classification_body)/2,
                                         prefix_only, sizeof(prefix_only)/2) == 0);
        assert(span_link_anchor_contains(slash_body, sizeof(slash_body)/2, slash_word, 3) == 0);
        assert(span_link_anchor_contains(backslash_body, sizeof(backslash_body)/2, backslash_word, 3) == 0);
        assert(span_link_anchor_contains(c0_body, sizeof(c0_body)/2, c0_word, 3) == 0);
        assert(span_link_anchor_contains(del_body, sizeof(del_body)/2, del_word, 3) == 0);
        assert(span_link_anchor_contains(nul_body, sizeof(nul_body)/2, nul_word, 3) == 0);
        assert(span_link_anchor_contains(body_lone_high, sizeof(body_lone_high)/2, word, 4) == 0);
        assert(span_link_anchor_contains(body_lone_low, sizeof(body_lone_low)/2, word, 4) == 0);
        assert(span_link_anchor_contains(anchor_then_lone_high, sizeof(anchor_then_lone_high)/2, word, 4) == 0);
        assert(span_link_anchor_contains(anchor_then_lone_low, sizeof(anchor_then_lone_low)/2, word, 4) == 0);
        assert(span_link_anchor_contains(double_space, sizeof(double_space)/2, word, 4) == 0);
        assert(span_link_anchor_contains(quoted_gt, sizeof(quoted_gt)/2, word, 4) == 0);
        assert(span_link_anchor_contains(merged_anchors, sizeof(merged_anchors)/2, word, 4) == 0);
        assert(span_link_anchor_contains(comment_dquote, sizeof(comment_dquote)/2, word, 4) == 0);
        assert(span_link_anchor_contains(comment_squote, sizeof(comment_squote)/2, word, 4) == 0);
        assert(span_link_anchor_contains(uppercase, sizeof(uppercase)/2, word, 4) == 1);
        assert(span_link_anchor_contains(slash_name, sizeof(slash_name)/2, word, 4) == 0);
        assert(span_link_anchor_contains(slash_upper_name, sizeof(slash_upper_name)/2, word, 4) == 0);
        assert(span_link_anchor_contains(slash_single_quote, sizeof(slash_single_quote)/2, word, 4) == 0);
        assert(span_link_anchor_contains(tab, sizeof(tab)/2, word, 4) == 1);
        assert(span_link_anchor_contains(newline, sizeof(newline)/2, word, 4) == 1);
        assert(span_link_anchor_contains(quoted_gt_target, sizeof(quoted_gt_target)/2, gt_word, 3) == 0);
        long_link[0] = '<'; long_link[1] = 'a'; long_link[2] = ' ';
        long_link[3] = 'h'; long_link[4] = 'r'; long_link[5] = 'e';
        long_link[6] = 'f'; long_link[7] = '='; long_link[8] = '"';
        for (li = 0; li < 257; ++li) {
            long_link[9 + li] = 'a';
            long_word[li] = 'a';
        }
        long_link[266] = '"'; long_link[267] = '>';
        assert(span_link_anchor_contains(long_link, 268, long_word, 257) == 0);
        long_link[265] = '"'; long_link[266] = '>';
        assert(span_link_anchor_contains(long_link, 267, long_word, 256) == 1);
        assert(span_link_anchor_contains(body, sizeof(body)/2, allowed, 0) == 0);
        assert(span_link_anchor_contains(body, 262145, allowed, sizeof(allowed)/2) == 0);
    }
    return 0;
}
