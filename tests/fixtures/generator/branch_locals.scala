import ifj26.*

@main def run(): Unit =
  var i=0
  while i<3 do
    val j=i+1
    if j!=2 then
      val text=toStr(j)
      print(text)
    else
      val text="x"
      print(text)
    i=j
