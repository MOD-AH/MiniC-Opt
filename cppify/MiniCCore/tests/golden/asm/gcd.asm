
gcd:
L0:
  NE [2], [1], #0
  IFFALSE [2], L1
  MOV [3], [1]
  MOD [4], [0], [1]
  MOV [1], [4]
  MOV [0], [3]
  GOTO L0
L1:
  RET [0]

main:
  PARAM #1071
  PARAM #462
  CALL [0], gcd, 2
  RET [0]
