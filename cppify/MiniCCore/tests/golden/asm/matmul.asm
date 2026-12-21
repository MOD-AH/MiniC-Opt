
main:
  ALLOC [0], #9
  STORE [0][#0], #0
  STORE [0][#1], #0
  STORE [0][#2], #0
  STORE [0][#3], #0
  STORE [0][#4], #0
  STORE [0][#5], #0
  STORE [0][#6], #0
  STORE [0][#7], #0
  STORE [0][#8], #0
  ALLOC [1], #9
  STORE [1][#0], #0
  STORE [1][#1], #0
  STORE [1][#2], #0
  STORE [1][#3], #0
  STORE [1][#4], #0
  STORE [1][#5], #0
  STORE [1][#6], #0
  STORE [1][#7], #0
  STORE [1][#8], #0
  ALLOC [2], #9
  STORE [2][#0], #0
  STORE [2][#1], #0
  STORE [2][#2], #0
  STORE [2][#3], #0
  STORE [2][#4], #0
  STORE [2][#5], #0
  STORE [2][#6], #0
  STORE [2][#7], #0
  STORE [2][#8], #0
  MOV [3], #0
  MOV [4], #0
  MOV [5], #0
  MOV [6], #3
  MOV [3], #0
L0:
  LT [7], [3], #9
  IFFALSE [7], L2
  ADD [8], [3], #1
  STORE [0][[3]], [8]
  ADD [9], [3], #1
  STORE [1][[3]], [9]
  STORE [2][[3]], #0
L1:
  ADD [10], [3], #1
  MOV [3], [10]
  GOTO L0
L2:
  MOV [3], #0
L3:
  LT [11], [3], [6]
  IFFALSE [11], L5
  MOV [4], #0
L6:
  LT [12], [4], [6]
  IFFALSE [12], L8
  MOV [13], #0
  MOV [5], #0
L9:
  LT [14], [5], [6]
  IFFALSE [14], L11
  MUL [15], [3], [6]
  ADD [16], [15], [5]
  LOAD [17], [0][[16]]
  MUL [18], [5], [6]
  ADD [19], [18], [4]
  LOAD [20], [1][[19]]
  MUL [21], [17], [20]
  ADD [22], [13], [21]
  MOV [13], [22]
L10:
  ADD [23], [5], #1
  MOV [5], [23]
  GOTO L9
L11:
  MUL [24], [3], [6]
  ADD [25], [24], [4]
  STORE [2][[25]], [13]
L7:
  ADD [26], [4], #1
  MOV [4], [26]
  GOTO L6
L8:
L4:
  ADD [27], [3], #1
  MOV [3], [27]
  GOTO L3
L5:
  LOAD [28], [2][#8]
  RET [28]
