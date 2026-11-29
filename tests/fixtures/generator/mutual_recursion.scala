import ifj26.*
def even(n:Int):Boolean=
  if n==0 then
    return true
  else
    return odd(n-1)
def odd(n:Int):Boolean=
  if n==0 then
    return false
  else
    return even(n-1)

@main def run(): Unit =
  print(even(6))
  print(even(5))
