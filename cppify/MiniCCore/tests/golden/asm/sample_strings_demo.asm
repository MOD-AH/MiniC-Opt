
reverse:
  PARAM [0]
  CALL [1], strlen, 1
  ADD [2], [0], [1]
  SUB [3], [2], #1
  MOV [4], [3]
L0:
  LT [5], [0], [4]
  IFFALSE [5], L1
  LOAD [6], [0][#0]
  MOV [7], [6]
  LOAD [8], [4][#0]
  MOV [9], [0]
  ADD [10], [9], #1
  MOV [0], [10]
  STORE [9][#0], [8]
  MOV [11], [4]
  SUB [12], [11], #1
  MOV [4], [12]
  STORE [11][#0], [7]
  GOTO L0
L1:

words:
  MOV [1], #0
  MOV [2], #0
L0:
  LOAD [3], [0][#0]
  IFFALSE [3], L2
  LOAD [4], [0][#0]
  CVTI [5], [4]
  PARAM [5]
  CALL [6], isspace, 1
  IFFALSE [6], L3
  MOV [2], #0
  GOTO L4
L3:
  IFFALSE [2], L6
  GOTO L5
L6:
  MOV [2], #1
  MOV [7], [1]
  ADD [8], [7], #1
  MOV [1], [8]
L5:
L4:
L1:
  MOV [9], [0]
  ADD [10], [9], #1
  MOV [0], [10]
  GOTO L0
L2:
  RET [1]

is_palindrome:
  MOV [1], #0
  PARAM [0]
  CALL [2], strlen, 1
  SUB [3], [2], #1
  MOV [4], [3]
L0:
  LT [5], [1], [4]
  IFFALSE [5], L1
  MOV [6], [1]
  ADD [7], [6], #1
  MOV [1], [7]
  LOAD [8], [0][[6]]
  CVTI [9], [8]
  PARAM [9]
  CALL [10], tolower, 1
  MOV [11], [4]
  SUB [12], [11], #1
  MOV [4], [12]
  LOAD [13], [0][[11]]
  CVTI [14], [13]
  PARAM [14]
  CALL [15], tolower, 1
  NE [16], [10], [15]
  IFFALSE [16], L2
  RET #0
L2:
  GOTO L0
L1:
  RET #1

main:
  ALLOC [0], #32
  STORE [0][#0], #99
  STORE [0][#1], #111
  STORE [0][#2], #109
  STORE [0][#3], #112
  STORE [0][#4], #105
  STORE [0][#5], #108
  STORE [0][#6], #101
  STORE [0][#7], #114
  STORE [0][#8], #0
  STORE [0][#9], #0
  STORE [0][#10], #0
  STORE [0][#11], #0
  STORE [0][#12], #0
  STORE [0][#13], #0
  STORE [0][#14], #0
  STORE [0][#15], #0
  STORE [0][#16], #0
  STORE [0][#17], #0
  STORE [0][#18], #0
  STORE [0][#19], #0
  STORE [0][#20], #0
  STORE [0][#21], #0
  STORE [0][#22], #0
  STORE [0][#23], #0
  STORE [0][#24], #0
  STORE [0][#25], #0
  STORE [0][#26], #0
  STORE [0][#27], #0
  STORE [0][#28], #0
  STORE [0][#29], #0
  STORE [0][#30], #0
  STORE [0][#31], #0
  PARAM [0]
  CALL reverse, 1
  PARAM "%s
"
  PARAM [0]
  CALL printf, 2
  PARAM "%d words
"
  ALLOC [1], #24
  STORE [1][#0], #32
  STORE [1][#1], #32
  STORE [1][#2], #116
  STORE [1][#3], #104
  STORE [1][#4], #101
  STORE [1][#5], #32
  STORE [1][#6], #113
  STORE [1][#7], #117
  STORE [1][#8], #105
  STORE [1][#9], #99
  STORE [1][#10], #107
  STORE [1][#11], #32
  STORE [1][#12], #32
  STORE [1][#13], #98
  STORE [1][#14], #114
  STORE [1][#15], #111
  STORE [1][#16], #119
  STORE [1][#17], #110
  STORE [1][#18], #32
  STORE [1][#19], #102
  STORE [1][#20], #111
  STORE [1][#21], #120
  STORE [1][#22], #32
  PARAM [1]
  CALL [2], words, 1
  PARAM [2]
  CALL printf, 2
  PARAM "%d %d
"
  ALLOC [3], #8
  STORE [3][#0], #82
  STORE [3][#1], #97
  STORE [3][#2], #99
  STORE [3][#3], #101
  STORE [3][#4], #99
  STORE [3][#5], #97
  STORE [3][#6], #114
  PARAM [3]
  CALL [4], is_palindrome, 1
  PARAM [4]
  ALLOC [5], #7
  STORE [5][#0], #67
  STORE [5][#1], #112
  STORE [5][#2], #112
  STORE [5][#3], #105
  STORE [5][#4], #102
  STORE [5][#5], #121
  PARAM [5]
  CALL [6], is_palindrome, 1
  PARAM [6]
  CALL printf, 3
  ALLOC [7], #64
  STORE [7][#0], #0
  STORE [7][#1], #0
  STORE [7][#2], #0
  STORE [7][#3], #0
  STORE [7][#4], #0
  STORE [7][#5], #0
  STORE [7][#6], #0
  STORE [7][#7], #0
  STORE [7][#8], #0
  STORE [7][#9], #0
  STORE [7][#10], #0
  STORE [7][#11], #0
  STORE [7][#12], #0
  STORE [7][#13], #0
  STORE [7][#14], #0
  STORE [7][#15], #0
  STORE [7][#16], #0
  STORE [7][#17], #0
  STORE [7][#18], #0
  STORE [7][#19], #0
  STORE [7][#20], #0
  STORE [7][#21], #0
  STORE [7][#22], #0
  STORE [7][#23], #0
  STORE [7][#24], #0
  STORE [7][#25], #0
  STORE [7][#26], #0
  STORE [7][#27], #0
  STORE [7][#28], #0
  STORE [7][#29], #0
  STORE [7][#30], #0
  STORE [7][#31], #0
  STORE [7][#32], #0
  STORE [7][#33], #0
  STORE [7][#34], #0
  STORE [7][#35], #0
  STORE [7][#36], #0
  STORE [7][#37], #0
  STORE [7][#38], #0
  STORE [7][#39], #0
  STORE [7][#40], #0
  STORE [7][#41], #0
  STORE [7][#42], #0
  STORE [7][#43], #0
  STORE [7][#44], #0
  STORE [7][#45], #0
  STORE [7][#46], #0
  STORE [7][#47], #0
  STORE [7][#48], #0
  STORE [7][#49], #0
  STORE [7][#50], #0
  STORE [7][#51], #0
  STORE [7][#52], #0
  STORE [7][#53], #0
  STORE [7][#54], #0
  STORE [7][#55], #0
  STORE [7][#56], #0
  STORE [7][#57], #0
  STORE [7][#58], #0
  STORE [7][#59], #0
  STORE [7][#60], #0
  STORE [7][#61], #0
  STORE [7][#62], #0
  STORE [7][#63], #0
  PARAM [7]
  PARAM "%s has %d letters"
  ALLOC [8], #10
  STORE [8][#0], #111
  STORE [8][#1], #112
  STORE [8][#2], #116
  STORE [8][#3], #105
  STORE [8][#4], #109
  STORE [8][#5], #105
  STORE [8][#6], #122
  STORE [8][#7], #101
  STORE [8][#8], #114
  PARAM [8]
  ALLOC [9], #10
  STORE [9][#0], #111
  STORE [9][#1], #112
  STORE [9][#2], #116
  STORE [9][#3], #105
  STORE [9][#4], #109
  STORE [9][#5], #105
  STORE [9][#6], #122
  STORE [9][#7], #101
  STORE [9][#8], #114
  PARAM [9]
  CALL [10], strlen, 1
  PARAM [10]
  CALL [11], sprintf, 4
  PARAM [7]
  CALL [12], puts, 1
  RET #0
