
main:
  MOV [0], #0
  MOV [1], #0
  MOV [2], #0
  MOV [3], #0
  MOV [0], #2.5
  MUL [4], [0], #4
  MOV [0], [4]
  CVTI [5], [0]
  MOV [2], [5]
  MOV [1], #7.9
  CVTI [6], [1]
  MOV [3], [6]
  MUL [7], [2], #10
  ADD [8], [7], [3]
  RET [8]
