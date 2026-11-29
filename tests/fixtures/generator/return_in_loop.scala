import ifj26.*
def find(n:Int):Int=
  var i=0
  while i<10 do
    val j=i+1
    if j==n then return j
    i=j
  return -1

@main def run(): Unit =
  print(find(3))
