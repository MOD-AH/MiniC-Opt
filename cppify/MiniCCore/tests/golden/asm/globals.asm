; -- global init --
  MOV [0], #10
  MOV [1], #32

add_globals:
  ADD [0], [1], [2]
  RET [0]

main:
  CALL [0], add_globals, 0
  RET [0]
