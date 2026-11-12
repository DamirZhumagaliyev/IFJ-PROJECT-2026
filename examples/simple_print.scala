import ifj26.*

def helper(): Int = 123

@main def start(): Unit =
  var number = 59
  print(number)
  print("\n")
  print(7)
  print("\n")
  print(69)
  number = 25
  print(number)
  print("\n")
  print(-67)
  print("\n")
  print("Hello world!\n")
  print(3.5)
  print("\n")
  print(-2.25)
  print("\n")

  var number2 = 2 + 3 * 4
  print(number2)
  print("\n")

  number2 = number2 / 3
  print(number2)
  print("\n")

  val quotient = 7 / 2.0
  print(quotient)
  print("\n")

  val result = 2 + 3.5 * 2
  print(result)
  print("\n")

  val message = "Hello" + " " + "world!\n"
  print(message)

  val number4: Double = 7
  val result4 = number4 / 2.0
  print(result4)
  print("\n")

  var number5: Double = 7
  number5 = 9
  val result5 = number5 / 2.0
  print(result5)
  print("\n")

  val number6 = 3.5
  if number6 < 4 then
    print("less\n")
  else
    print("unexpected\n")

  if number6 <= 3.5 then
    print("equal boundary\n")
  else
    print("unexpected\n")

  val word = "apple"

  if word < "banana" then
    print("comes first\n")
  else
    print("comes later\n")

  if word == "apple" then
    print("same word\n")
  else
    print("different word\n")
  val unit: Unit = ()
  print(unit)
  print(" ")
  print(())
  print("\n")
  val result6 = print("A")
  print(result6)
  print("\n")
